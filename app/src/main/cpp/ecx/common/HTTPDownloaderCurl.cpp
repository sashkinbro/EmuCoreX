// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "common/HTTPDownloaderCurl.h"
#include "common/Assertions.h"
#include "common/Console.h"
#include "common/StringUtil.h"
#include "common/Timer.h"

#include "fmt/format.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <string_view>

#ifdef __ANDROID__
#include <unistd.h>
#endif

namespace
{
	// OpenSSL writes to its socket with write(), so a connection which the network has already
	// dropped raises SIGPIPE, and that ends the process. The signal stays pending on the thread while
	// it is blocked, so it has to be taken away before the old mask comes back: restoring the mask
	// first would deliver it. The old mask is restored as it was, ART keeps SIGPIPE blocked.
	class ScopedSigpipeBlock
	{
	public:
		ScopedSigpipeBlock()
		{
			sigemptyset(&m_pipe);
			sigaddset(&m_pipe, SIGPIPE);
			sigset_t pending;
			sigemptyset(&pending);
			sigpending(&pending);
			m_was_pending = (sigismember(&pending, SIGPIPE) == 1);
			m_blocked = (pthread_sigmask(SIG_BLOCK, &m_pipe, &m_old_mask) == 0);
			if (!m_blocked)
				Console.Warning("Failed to block SIGPIPE");
		}

		~ScopedSigpipeBlock()
		{
			if (!m_blocked)
				return;

			if (!m_was_pending)
			{
				const timespec no_wait = {};
				while (sigtimedwait(&m_pipe, nullptr, &no_wait) < 0 && errno == EINTR)
					;
			}
			pthread_sigmask(SIG_SETMASK, &m_old_mask, nullptr);
		}

		ScopedSigpipeBlock(const ScopedSigpipeBlock&) = delete;
		ScopedSigpipeBlock& operator=(const ScopedSigpipeBlock&) = delete;

	private:
		sigset_t m_pipe;
		sigset_t m_old_mask;
		bool m_was_pending = false;
		bool m_blocked = false;
	};
} // namespace

HTTPDownloaderCurl::HTTPDownloaderCurl()
	: HTTPDownloader()
{
}

HTTPDownloaderCurl::~HTTPDownloaderCurl()
{
	// Closing a TLS connection writes to it too.
	const ScopedSigpipeBlock sigpipe_block;

	// Nobody is left to hear about these.
	for (HTTPDownloader::Request* request : m_pending_http_requests)
		CloseRequest(request);
	m_pending_http_requests.clear();

	if (m_multi_handle)
		curl_multi_cleanup(m_multi_handle);
}

std::unique_ptr<HTTPDownloader> HTTPDownloader::Create(std::string user_agent)
{
	std::unique_ptr<HTTPDownloaderCurl> instance(std::make_unique<HTTPDownloaderCurl>());
	if (!instance->Initialize(std::move(user_agent)))
		return {};

	return instance;
}

static bool s_curl_initialized = false;
static std::once_flag s_curl_initialized_once_flag;

#ifdef __ANDROID__
static std::mutex s_android_ca_bundle_mutex;
static std::string s_android_ca_bundle_path;

static std::string GetAndroidCABundlePath()
{
	std::lock_guard lock(s_android_ca_bundle_mutex);
	return s_android_ca_bundle_path;
}

void HTTPDownloaderCurl::SetCABundlePath(std::string path)
{
	std::lock_guard lock(s_android_ca_bundle_mutex);
	s_android_ca_bundle_path = std::move(path);
}
#endif

bool HTTPDownloaderCurl::Initialize(std::string user_agent)
{
	if (!s_curl_initialized)
	{
		std::call_once(s_curl_initialized_once_flag, []() {
			s_curl_initialized = curl_global_init(CURL_GLOBAL_ALL) == CURLE_OK;
			if (s_curl_initialized)
			{
				std::atexit([]() {
					curl_global_cleanup();
					s_curl_initialized = false;
				});
			}
		});
		if (!s_curl_initialized)
		{
			Console.Error("curl_global_init() failed");
			return false;
		}
	}

	m_multi_handle = curl_multi_init();
	if (!m_multi_handle)
	{
		Console.Error("curl_multi_init() failed");
		return false;
	}

	m_user_agent = std::move(user_agent);
	return true;
}

size_t HTTPDownloaderCurl::WriteCallback(char* ptr, size_t size, size_t nmemb, void* userdata)
{
	Request* req = static_cast<Request*>(userdata);
	const size_t current_size = req->data.size();
	const size_t transfer_size = size * nmemb;
	const size_t new_size = current_size + transfer_size;
	req->data.resize(new_size);
	req->start_time = Common::Timer::GetCurrentValue();
	std::memcpy(&req->data[current_size], ptr, transfer_size);

	if (req->content_length == 0)
	{
		curl_off_t length;
		if (curl_easy_getinfo(req->handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length) == CURLE_OK)
			req->content_length = static_cast<u32>(length);
	}

	return nmemb;
}

HTTPDownloader::Request* HTTPDownloaderCurl::InternalCreateRequest()
{
	Request* req = new Request();
	req->handle = curl_easy_init();
	if (!req->handle)
	{
		delete req;
		return nullptr;
	}

	return req;
}

void HTTPDownloaderCurl::InternalPollRequests()
{
	const ScopedSigpipeBlock sigpipe_block;

	int running_handles;
	const CURLMcode err = curl_multi_perform(m_multi_handle, &running_handles);
	if (err != CURLM_OK)
		Console.Error(fmt::format("curl_multi_perform() returned {}", static_cast<int>(err)));

	for (;;)
	{
		int msgq;
		struct CURLMsg* msg = curl_multi_info_read(m_multi_handle, &msgq);
		if (!msg)
			break;

		if (msg->msg != CURLMSG_DONE)
		{
			Console.Warning(fmt::format("Unexpected multi message {}", static_cast<int>(msg->msg)));
			continue;
		}

		Request* req;
		if (curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE, &req) != CURLE_OK)
		{
			Console.Error("curl_easy_getinfo() failed");
			continue;
		}

		if (msg->data.result == CURLE_OK)
		{
			long response_code = 0;
			curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &response_code);
			req->status_code = static_cast<s32>(response_code);

			char* content_type = nullptr;
			if (curl_easy_getinfo(req->handle, CURLINFO_CONTENT_TYPE, &content_type) == CURLE_OK && content_type)
				req->content_type = content_type;

			DevCon.WriteLn(fmt::format("Request for '{}' returned status code {} and {} bytes", req->url, req->status_code, req->data.size()));
		}
		else
		{
			long response_code = 0;
			curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &response_code);
			const char* error_text = curl_easy_strerror(msg->data.result);
			req->status_code = HTTP_STATUS_ERROR;
			if (error_text && *error_text)
			{
				const std::string_view error_message(error_text);
				req->data.assign(error_message.begin(), error_message.end());
				req->data.push_back('\0');
			}
			Console.Error(fmt::format(
				"Request for '{}' returned error {} ({})", req->url, static_cast<int>(msg->data.result), error_text ? error_text : ""));
		}

		req->state.store(Request::State::Complete, std::memory_order_release);
	}
}

bool HTTPDownloaderCurl::StartRequest(HTTPDownloader::Request* request)
{
	Request* req = static_cast<Request*>(request);
	curl_easy_setopt(req->handle, CURLOPT_URL, request->url.c_str());
	curl_easy_setopt(req->handle, CURLOPT_USERAGENT, m_user_agent.c_str());
	curl_easy_setopt(req->handle, CURLOPT_WRITEFUNCTION, &HTTPDownloaderCurl::WriteCallback);
	curl_easy_setopt(req->handle, CURLOPT_WRITEDATA, req);
	curl_easy_setopt(req->handle, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(req->handle, CURLOPT_PRIVATE, req);
	curl_easy_setopt(req->handle, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(req->handle, CURLOPT_ACCEPT_ENCODING, "");

#ifdef __ANDROID__
	req->ca_info_path = GetAndroidCABundlePath();
	if (!req->ca_info_path.empty() && access(req->ca_info_path.c_str(), R_OK) == 0)
	{
		curl_easy_setopt(req->handle, CURLOPT_CAINFO, req->ca_info_path.c_str());
	}
	else
	{
		const char* ca_path = nullptr;
		if (access("/apex/com.android.conscrypt/cacerts", R_OK) == 0)
			ca_path = "/apex/com.android.conscrypt/cacerts";
		else if (access("/system/etc/security/cacerts", R_OK) == 0)
			ca_path = "/system/etc/security/cacerts";
		if (ca_path)
			curl_easy_setopt(req->handle, CURLOPT_CAPATH, ca_path);
	}
#endif

	req->headers = curl_slist_append(req->headers, "Accept: application/json");
	if (request->type == Request::Type::Post)
	{
		req->headers = curl_slist_append(req->headers, "Content-Type: application/x-www-form-urlencoded");
		curl_easy_setopt(req->handle, CURLOPT_POST, 1L);
		curl_easy_setopt(req->handle, CURLOPT_POSTFIELDS, request->post_data.c_str());
	}
	if (req->headers)
		curl_easy_setopt(req->handle, CURLOPT_HTTPHEADER, req->headers);

	DevCon.WriteLn(fmt::format("Started HTTP request for '{}'", req->url));
	req->state.store(Request::State::Started, std::memory_order_release);
	req->start_time = Common::Timer::GetCurrentValue();

	const CURLMcode err = curl_multi_add_handle(m_multi_handle, req->handle);
	if (err != CURLM_OK)
	{
		Console.Error(fmt::format("curl_multi_add_handle() returned {}", static_cast<int>(err)));

		// The request lock is held here, so the callback can't be called: it may start a new request.
		// The next poll reports the failure and closes the request like any other finished one.
		req->status_code = HTTP_STATUS_ERROR;
		req->state.store(Request::State::Complete, std::memory_order_release);
	}

	return true;
}

void HTTPDownloaderCurl::CloseRequest(HTTPDownloader::Request* request)
{
	Request* req = static_cast<Request*>(request);
	pxAssert(req->handle);
	const ScopedSigpipeBlock sigpipe_block;
	curl_multi_remove_handle(m_multi_handle, req->handle);
	curl_easy_cleanup(req->handle);
	if (req->headers)
		curl_slist_free_all(req->headers);
	delete req;
}
