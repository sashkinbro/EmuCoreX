# All flags, libraries, etc, that are shared between ECX compilation files
add_library(ECX_FLAGS INTERFACE)

if(LTO_ECX_CORE)
	# Fixes issues with some compiler + linker combinations
	add_library(ECX OBJECT)
else()
	add_library(ECX)
endif()
target_link_libraries(ECX PRIVATE ECX_FLAGS)

target_compile_features(ECX_FLAGS INTERFACE cxx_std_17)
target_compile_definitions(ECX_FLAGS INTERFACE "${ECX_DEFS}")
target_compile_options(ECX_FLAGS INTERFACE "${ECX_WARNINGS}")

# Check that people use the good file
if(NOT TOP_CMAKE_WAS_SOURCED)
	message(FATAL_ERROR "
	You did not 'cmake' the good CMakeLists.txt file. Use the one in the top dir.
	It is advice to delete all wrongly generated cmake stuff => CMakeFiles & CMakeCache.txt")
endif()

target_compile_options(ECX_FLAGS INTERFACE
	-ffp-contract=fast
	-fno-strict-aliasing
	-Wstrict-aliasing # Allow to track strict aliasing issue.
	-Wno-parentheses
	-Wno-missing-braces
	-Wno-unknown-pragmas
)

# Main ecx source
set(ecxSources
	Achievements.cpp
	BuildVersion.cpp
	Cache.cpp
	COP0.cpp
	COP2.cpp
	Counters.cpp
	Dmac.cpp
	GameDatabase.cpp
	Elfheader.cpp
	FW.cpp
	FiFo.cpp
	FPU.cpp
	GameList.cpp
	Gif.cpp
	Gif_Logger.cpp
	Gif_Unit.cpp
	GS.cpp
	GSDumpReplayer.cpp
	Host.cpp
	Hotkeys.cpp
	Hw.cpp
	HwRead.cpp
	HwWrite.cpp
	LayeredSettingsInterface.cpp
	INISettingsInterface.cpp
	Interpreter.cpp
	IopBios.cpp
	IopCounters.cpp
	IopDma.cpp
	IopGte.cpp
	IopHw.cpp
	IopIrq.cpp
	IopMem.cpp
	PINE.cpp
	Mdec.cpp
	Memory.cpp
	MMI.cpp
	MTGS.cpp
	MTVU.cpp
	OpcodeFamilies.cpp
	VU1Fingerprint.cpp
	Patch.cpp
	EcxConfig.cpp
	PerformanceMetrics.cpp
	R3000A.cpp
	R3000AInterpreter.cpp
	R3000AOpcodeTables.cpp
	IopThread/IopChannels.cpp
	IopThread/IopPlacement.cpp
	IopThread/IopThread.cpp
	IopThread/IopThreadMode.cpp
	IopThread/IopThreadVm.cpp
	R5900.cpp
	R5900OpcodeImpl.cpp
	R5900OpcodeTables.cpp
	SaveState.cpp
	SaveStateLegacy.cpp
	ShiftJisToUnicode.cpp
	Sif.cpp
	Sif0.cpp
	Sif1.cpp
	sif2.cpp
	SIO/Sio.cpp
	SIO/Sio2.cpp
	SIO/Sio0.cpp
	SIO/Multitap/MultitapProtocol.cpp
	SIO/Memcard/MemoryCardFile.cpp
	SIO/Memcard/MemoryCardFolder.cpp
	SIO/Memcard/MemoryCardProtocol.cpp
	SourceLog.cpp
	SPR.cpp
	StateWrapper.cpp
	Vif0_Dma.cpp
	Vif1_Dma.cpp
	Vif1_MFIFO.cpp
	Vif.cpp
	Vif_Codes.cpp
	Vif_Transfer.cpp
	Vif_Unpack.cpp
	VMManager.cpp
	vtlb.cpp
	VU0.cpp
	VUmicro.cpp
	VU0micro.cpp
	VU0microInterp.cpp
	VU1micro.cpp
	VU1microInterp.cpp
	VUflags.cpp
	VUmicroMem.cpp
	VUops.cpp
)

# Main ecx header
set(ecxHeaders
	Achievements.h
	BuildVersion.h
	Cache.h
	Common.h
	Config.h
	COP0.h
	Counters.h
	Dmac.h
	GameDatabase.h
	Elfheader.h
	FW.h
	GameList.h
	Gif.h
	Gif_Unit.h
	GS.h
	GSDumpReplayer.h
	Hardware.h
	Host.h
	Hw.h
	INISettingsInterface.h
	IopBios.h
	IopCounters.h
	IopDma.h
	IopGte.h
	IopHw.h
	IopMem.h
	LayeredSettingsInterface.h
	PINE.h
	Mdec.h
	MTGS.h
	MTVU.h
	Memory.h
	MemoryTypes.h
	Patch.h
	PerformanceMetrics.h
	PrecompiledHeader.h
	R3000A.h
	R5900.h
	R5900OpcodeTables.h
	SaveState.h
	SaveStateLegacy.h
	ShaderCacheVersion.h
	Sifcmd.h
	Sif.h
	SIO/Sio.h
	SIO/Sio2.h
	SIO/Sio0.h
	SIO/SioTypes.h
	SIO/Multitap/MultitapProtocol.h
	SIO/Memcard/MemoryCardFile.h
	SIO/Memcard/MemoryCardFolder.h
	SIO/Memcard/MemoryCardProtocol.h
	SPR.h
	SupportURLs.h
	StateWrapper.h
	Vif_Dma.h
	Vif.h
	Vif_Unpack.h
	VMManager.h
	vtlb.h
	VUflags.h
	VUmicro.h
	VUops.h)

# CDVD sources
set(ecxCDVDSources
	CDVD/BlockdumpFileReader.cpp
	CDVD/Ps1CD.cpp
	CDVD/CDVDcommon.cpp
	CDVD/CDVD.cpp
	CDVD/CDVDdiscReader.cpp
	CDVD/CDVDisoReader.cpp
	CDVD/CDVDdiscThread.cpp
	CDVD/FlatFileReader.cpp
	CDVD/InputIsoFile.cpp
	CDVD/IsoHasher.cpp
	CDVD/IsoReader.cpp
	CDVD/OutputIsoFile.cpp
	CDVD/ChdFileReader.cpp
	CDVD/CsoFileReader.cpp
	CDVD/GzippedFileReader.cpp
	CDVD/ThreadedFileReader.cpp
	)

# CDVD headers
set(ecxCDVDHeaders
	CDVD/BlockdumpFileReader.h
	CDVD/Ps1CD.h
	CDVD/CDVDcommon.h
	CDVD/CDVD.h
	CDVD/CDVD_internal.h
	CDVD/CDVDdiscReader.h
	CDVD/ChdFileReader.h
	CDVD/CsoFileReader.h
	CDVD/FlatFileReader.h
	CDVD/GzippedFileReader.h
	CDVD/ThreadedFileReader.h
	CDVD/IsoFileFormats.h
	CDVD/IsoHasher.h
	CDVD/IsoReader.h
	CDVD/zlib_indexed.h
	)

# SPU2 sources
set(ecxSPU2Sources
	SPU2/ADSR.cpp
	SPU2/Debug.cpp
	SPU2/Dma.cpp
	SPU2/spu2.cpp
	SPU2/ReadInput.cpp
	SPU2/RegTable.cpp
	SPU2/Reverb.cpp
	SPU2/spu2freeze.cpp
	SPU2/spu2freeze-legacy.cpp
	SPU2/spu2sys.cpp
	SPU2/Wavedump_wav.cpp
)

set(ecxSPU2SourcesUnshared
	SPU2/Mixer.cpp
	SPU2/ReverbResample.cpp
)

# SPU2 headers
set(ecxSPU2Headers
	SPU2/Debug.h
	SPU2/defs.h
	SPU2/Dma.h
	SPU2/interpolate_table.h
	SPU2/spu2.h
	SPU2/regs.h
	SPU2/spdif.h
)

# DEV9 sources
set(ecxDEV9Sources
	DEV9/AdapterUtils.cpp
	DEV9/ATA/Commands/ATA_Command.cpp
	DEV9/ATA/Commands/ATA_CmdDMA.cpp
	DEV9/ATA/Commands/ATA_CmdExecuteDeviceDiag.cpp
	DEV9/ATA/Commands/ATA_CmdNoData.cpp
	DEV9/ATA/Commands/ATA_CmdPIOData.cpp
	DEV9/ATA/Commands/ATA_CmdSMART.cpp
	DEV9/ATA/Commands/ATA_SCE.cpp
	DEV9/ATA/ATA_Info.cpp
	DEV9/ATA/ATA_State.cpp
	DEV9/ATA/ATA_Transfer.cpp
	DEV9/ATA/HddCreate.cpp
	DEV9/InternalServers/DHCP_Logger.cpp
	DEV9/InternalServers/DHCP_Server.cpp
	DEV9/InternalServers/DNS_Logger.cpp
	DEV9/InternalServers/DNS_Server.cpp
	DEV9/LocalLinkAdapter.cpp
	DEV9/InternetLinkAdapter.cpp
	DEV9/PacketReader/ARP/ARP_Packet.cpp
	DEV9/PacketReader/ARP/ARP_PacketEditor.cpp
	DEV9/PacketReader/IP/ICMP/ICMP_Packet.cpp
	DEV9/PacketReader/IP/TCP/TCP_Options.cpp
	DEV9/PacketReader/IP/TCP/TCP_Packet.cpp
	DEV9/PacketReader/IP/UDP/DHCP/DHCP_Options.cpp
	DEV9/PacketReader/IP/UDP/DHCP/DHCP_Packet.cpp
	DEV9/PacketReader/IP/UDP/DNS/DNS_Classes.cpp
	DEV9/PacketReader/IP/UDP/DNS/DNS_Packet.cpp
	DEV9/PacketReader/IP/UDP/UDP_Packet.cpp
	DEV9/PacketReader/IP/IP_Options.cpp
	DEV9/PacketReader/IP/IP_Packet.cpp
	DEV9/PacketReader/EthernetFrame.cpp
	DEV9/PacketReader/EthernetFrameEditor.cpp
	DEV9/Sessions/BaseSession.cpp
	DEV9/Sessions/ICMP_Session/ICMP_Session.cpp
	DEV9/Sessions/TCP_Session/TCP_Session.cpp
	DEV9/Sessions/TCP_Session/TCP_Session_In.cpp
	DEV9/Sessions/TCP_Session/TCP_Session_Out.cpp
	DEV9/Sessions/UDP_Session/UDP_Common.cpp
	DEV9/Sessions/UDP_Session/UDP_FixedPort.cpp
	DEV9/Sessions/UDP_Session/UDP_Session.cpp
	DEV9/smap.cpp
	DEV9/sockets.cpp
	DEV9/DEV9.cpp
	DEV9/flash.cpp
	DEV9/pcap_io.cpp
	DEV9/net.cpp
#ARCADE
	DEV9/ACRAM.cpp
	DEV9/ACSRAM.cpp
	DEV9/ACATA.cpp
	DEV9/ACATA_IO.cpp
	DEV9/ACATA_IO_CHD.cpp
	DEV9/ACATAPI.cpp
	DEV9/ACJV.cpp
	DEV9/ACUART.cpp
	DEV9/ACCORE.cpp
	)

# DEV9 headers
set(ecxDEV9Headers
	DEV9/AdapterUtils.h
	DEV9/InternetLinkAdapter.h
	DEV9/ATA/ATA.h
	DEV9/ATA/HddCreate.h
	DEV9/DEV9.h
	DEV9/InternalServers/DHCP_Logger.h
	DEV9/InternalServers/DHCP_Server.h
	DEV9/InternalServers/DNS_Logger.h
	DEV9/InternalServers/DNS_Server.h
	DEV9/net.h
	DEV9/PacketReader/ARP/ARP_Packet.h
	DEV9/PacketReader/ARP/ARP_PacketEditor.h
	DEV9/PacketReader/IP/ICMP/ICMP_Packet.h
	DEV9/PacketReader/IP/TCP/TCP_Options.h
	DEV9/PacketReader/IP/TCP/TCP_Packet.h
	DEV9/PacketReader/IP/UDP/DHCP/DHCP_Options.h
	DEV9/PacketReader/IP/UDP/DHCP/DHCP_Packet.h
	DEV9/PacketReader/IP/UDP/DNS/DNS_Classes.h
	DEV9/PacketReader/IP/UDP/DNS/DNS_Enums.h
	DEV9/PacketReader/IP/UDP/DNS/DNS_Packet.h
	DEV9/PacketReader/IP/UDP/UDP_Packet.h
	DEV9/PacketReader/IP/IP_Address.h
	DEV9/PacketReader/IP/IP_Options.h
	DEV9/PacketReader/IP/IP_Packet.h
	DEV9/PacketReader/IP/IP_Payload.h
	DEV9/PacketReader/EthernetFrame.h
	DEV9/PacketReader/EthernetFrameEditor.h
	DEV9/PacketReader/MAC_Address.h
	DEV9/PacketReader/NetLib.h
	DEV9/PacketReader/Payload.h
	DEV9/pcap_io.h
	DEV9/Sessions/BaseSession.h
	DEV9/Sessions/ICMP_Session/ICMP_Session.h
	DEV9/Sessions/TCP_Session/TCP_Session.h
	DEV9/Sessions/UDP_Session/UDP_Common.h
	DEV9/Sessions/UDP_Session/UDP_FixedPort.h
	DEV9/Sessions/UDP_Session/UDP_BaseSession.h
	DEV9/Sessions/UDP_Session/UDP_Session.h
	DEV9/SimpleQueue.h
	DEV9/smap.h
	DEV9/sockets.h
	DEV9/ThreadSafeMap.h
	)

# USB sources
set(ecxUSBSources
	USB/USB.cpp
	USB/deviceproxy.cpp
	USB/qemu-usb/bus.cpp
	USB/qemu-usb/core.cpp
	USB/qemu-usb/desc.cpp
	USB/qemu-usb/hid.cpp
	USB/qemu-usb/input-keymap-qcode-to-qnum.cpp
	USB/qemu-usb/usb-ohci.cpp
	USB/shared/ringbuffer.cpp
	USB/usb-eyetoy/cam-jpeg.cpp
	USB/usb-eyetoy/jo_mpeg.cpp
	USB/usb-eyetoy/usb-eyetoy-webcam.cpp
	USB/usb-hid/usb-hid.cpp
	USB/usb-lightgun/guncon2.cpp
	USB/usb-mic/audiodev-cubeb.cpp
	USB/usb-mic/usb-headset.cpp
	USB/usb-mic/usb-mic.cpp
	USB/usb-msd/usb-msd.cpp
	USB/usb-pad/lg/lg_ff.cpp
	USB/usb-pad/usb-buzz.cpp
	USB/usb-pad/usb-gametrak.cpp
	USB/usb-pad/usb-realplay.cpp
	USB/usb-pad/usb-pad-ff.cpp
	USB/usb-pad/usb-pad-sdl-ff.cpp
	USB/usb-pad/usb-pad.cpp
	USB/usb-pad/usb-seamic.cpp
	USB/usb-pad/usb-train.cpp
	USB/usb-pad/usb-trance-vibrator.cpp
	USB/usb-pad/usb-turntable.cpp
	USB/usb-printer/usb-printer.cpp
)

# USB headers
set(ecxUSBHeaders
	USB/USB.h
	USB/deviceproxy.h
	USB/qemu-usb/USBinternal.h
	USB/qemu-usb/desc.h
	USB/qemu-usb/hid.h
	USB/qemu-usb/input-keymap.h
	USB/qemu-usb/queue.h
	USB/qemu-usb/qusb.h
	USB/shared/ringbuffer.h
	USB/usb-eyetoy/cam-jpeg.h
	USB/usb-eyetoy/jo_mpeg.h
	USB/usb-eyetoy/ov519.h
	USB/usb-eyetoy/usb-eyetoy-webcam.h
	USB/usb-eyetoy/videodev.h
	USB/usb-hid/usb-hid.h
	USB/usb-lightgun/guncon2.h
	USB/usb-mic/audio.h
	USB/usb-mic/audiodev-cubeb.h
	USB/usb-mic/audiodev-noop.h
	USB/usb-mic/audiodev.h
	USB/usb-mic/usb-headset.h
	USB/usb-mic/usb-mic.h
	USB/usb-msd/usb-msd.h
	USB/usb-pad/lg/lg_ff.h
	USB/usb-pad/usb-buzz.h
	USB/usb-pad/usb-gametrak.h
	USB/usb-pad/usb-realplay.h
	USB/usb-pad/usb-pad-sdl-ff.h
	USB/usb-pad/usb-pad.h
	USB/usb-pad/usb-train.h
	USB/usb-pad/usb-trance-vibrator.h
	USB/usb-printer/usb-printer.h
)

# Host PAD
set(ecxPADSources
	SIO/Pad/Pad.cpp
	SIO/Pad/PadBase.cpp
	SIO/Pad/PadDualshock2.cpp
	SIO/Pad/PadGuitar.cpp
	SIO/Pad/PadJogcon.cpp
	SIO/Pad/PadNegcon.cpp
	SIO/Pad/PadPopn.cpp
	SIO/Pad/PadNotConnected.cpp
)
set(ecxPADHeaders
	SIO/Pad/Pad.h
	SIO/Pad/PadBase.h
	SIO/Pad/PadDualshock2.h
	SIO/Pad/PadGuitar.h
	SIO/Pad/PadJogcon.h
	SIO/Pad/PadNegcon.h
	SIO/Pad/PadPopn.h
	SIO/Pad/PadNotConnected.h
	SIO/Pad/PadTypes.h
)

# GS sources
set(ecxGSSourcesUnshared
	GS/GSBlock.cpp
	GS/GSLocalMemoryMultiISA.cpp
	GS/GSXXH.cpp
	GS/Renderers/Common/GSVertexTraceFMM.cpp
	GS/Renderers/HW/GSRendererHWMultiISA.cpp
	GS/Renderers/SW/GSDrawScanline.cpp
	GS/Renderers/SW/GSRasterizer.cpp
	GS/Renderers/SW/GSRendererSW.cpp
)

list(APPEND ecxGSSourcesUnshared
	GS/Renderers/SW/GSDrawScanlineCodeGenerator.arm64.cpp
	GS/Renderers/SW/GSSetupPrimCodeGenerator.arm64.cpp
)

set(ecxGSSources
	GS/GS.cpp
	GS/GSCapture.cpp
	GS/GSClut.cpp
	GS/GSDrawingContext.cpp
	GS/GSDrawingEnvironment.cpp
	GS/GSDrawWeave.cpp
	GS/GSDump.cpp
	GS/GSLocalMemory.cpp
	GS/GSLzma.cpp
	GS/GSPerfMon.cpp
	GS/GSPng.cpp
	GS/GSRingHeap.cpp
	GS/GSBlockHash.cpp
	GS/GSCompileQueue.cpp
	GS/GSState.cpp
	GS/GSTables.cpp
	GS/GSUtil.cpp
	GS/GSVector.cpp
	GS/MultiISA.cpp
	GS/Renderers/Common/GSDevice.cpp
	GS/Renderers/Common/GSPassScheduler.cpp
	GS/Renderers/Common/GSDirtyRect.cpp
	GS/Renderers/Common/GSFunctionMap.cpp
	GS/Renderers/Common/GSGPUProfile.cpp
	GS/Renderers/Common/GSFieldShiftDetector.cpp
	GS/Renderers/Common/GSRenderer.cpp
	GS/Renderers/Common/GSTexture.cpp
	GS/Renderers/Common/GSVertexTrace.cpp
	GS/Renderers/Null/GSRendererNull.cpp
	GS/Renderers/HW/GSHwHack.cpp
	GS/Renderers/HW/GSLineRuns.cpp
	GS/Renderers/HW/GSRendererHW.cpp
	GS/Renderers/HW/GSTextureCache.cpp
	GS/Renderers/HW/GSTextureReplacementLoaders.cpp
	GS/Renderers/HW/GSTextureReplacements.cpp
	GS/Renderers/HW/GSTextureUpscaler.cpp
	GS/Renderers/SW/GSTextureCacheSW.cpp
	)

# GS headers
set(ecxGSHeaders
	GS/GSAlignedClass.h
	GS/GSBlock.h
	GS/GSCapture.h
	GS/GSClut.h
	GS/GSDrawingContext.h
	GS/GSDrawingEnvironment.h
	GS/GSDump.h
	GS/GSExtra.h
	GS/GSGL.h
	GS/GSRegs.h
	GS/GS.h
	GS/GSJobQueue.h
	GS/GSLocalMemory.h
	GS/GSLzma.h
	GS/GSPerfMon.h
	GS/GSPng.h
	GS/GSRingHeap.h
	GS/GSBlockHash.h
	GS/GSCompileQueue.h
	GS/GSState.h
	GS/GSTables.h
	GS/GSUtil.h
	GS/GSVector.h
	GS/GSXXH.h
	GS/MultiISA.h
	GS/Renderers/Common/GSDevice.h
	GS/Renderers/Common/GSPassScheduler.h
	GS/Renderers/Common/GSCopyRoadBlendingPolicy.h
	GS/Renderers/Common/GSSelfReadRoadPolicy.h
	GS/Renderers/Common/GSDirtyRect.h
	GS/Renderers/Common/GSFastList.h
	GS/Renderers/Common/GSFunctionMap.h
	GS/Renderers/Common/GSGPUProfile.h
	GS/Renderers/Common/GSRenderer.h
	GS/Renderers/Common/GSShaderEnums.h
	GS/Renderers/Common/GSTexture.h
	GS/Renderers/Common/GSVertex.h
	GS/Renderers/Common/GSVertexTrace.h
	GS/Renderers/Null/GSRendererNull.h
	GS/Renderers/HW/GSHwHack.h
	GS/Renderers/HW/GSRendererHW.h
	GS/Renderers/HW/GSTextureCache.h
	GS/Renderers/HW/GSTextureReplacements.h
	GS/Renderers/HW/GSVertexHW.h
	GS/Renderers/SW/GSDrawScanline.h
	GS/Renderers/SW/GSRasterizer.h
	GS/Renderers/SW/GSRendererSW.h
	GS/Renderers/SW/GSScanlineEnvironment.h
	GS/Renderers/SW/GSTextureCacheSW.h
	GS/Renderers/SW/GSVertexSW.h
	)

list(APPEND ecxGSHeaders
	GS/GSVector4_arm64.h
	GS/GSVector4i_arm64.h
)

if(USE_OPENGL)
	list(APPEND ecxGSSources
		GS/Renderers/OpenGL/GLContext.cpp
		GS/Renderers/OpenGL/GLProgram.cpp
		GS/Renderers/OpenGL/GLShaderCache.cpp
		GS/Renderers/OpenGL/GLState.cpp
		GS/Renderers/OpenGL/GLStreamBuffer.cpp
		GS/Renderers/OpenGL/GSDeviceOGL.cpp
		GS/Renderers/OpenGL/GSTextureOGL.cpp
	)
	list(APPEND ecxGSHeaders
		GS/Renderers/OpenGL/GLContext.h
		GS/Renderers/OpenGL/GLProgram.h
		GS/Renderers/OpenGL/GLShaderCache.h
		GS/Renderers/OpenGL/GLState.h
		GS/Renderers/OpenGL/GLStreamBuffer.h
		GS/Renderers/OpenGL/GSDeviceOGL.h
		GS/Renderers/OpenGL/GSTextureOGL.h
	)
	target_link_libraries(ECX_FLAGS INTERFACE glad)

	list(APPEND ecxGSSources
		GS/Renderers/OpenGL/GLContextEGL.cpp
		GS/Renderers/OpenGL/GLContextEGLAndroid.cpp
	)
	list(APPEND ecxGSHeaders
		GS/Renderers/OpenGL/GLContextEGL.h
		GS/Renderers/OpenGL/GLContextEGLAndroid.h
	)
endif()

if(USE_VULKAN)
	list(APPEND ecxGSSources
		GS/Renderers/Vulkan/GSDeviceVK.cpp
		GS/Renderers/Vulkan/GSLsfg.cpp
		GS/Renderers/Vulkan/GSLsfgLegacy.cpp
		GS/Renderers/Vulkan/GSLsfgNative.cpp
		GS/Renderers/Vulkan/GSTextureVK.cpp
		GS/Renderers/Vulkan/vk_mem_alloc.cpp
		GS/Renderers/Vulkan/VKBakedShaderPack.cpp
		GS/Renderers/Vulkan/VKBuilders.cpp
		GS/Renderers/Vulkan/VKCommandThread.cpp
		GS/Renderers/Vulkan/VKLoader.cpp
		GS/Renderers/Vulkan/VKLivePipelineCache.cpp
		GS/Renderers/Vulkan/VKShaderCache.cpp
		GS/Renderers/Vulkan/VKStreamBuffer.cpp
		GS/Renderers/Vulkan/VKSwapChain.cpp
	)
	if(EMUCOREX_HAVE_LSFG)
		list(APPEND ecxGSSources
			GS/Renderers/Vulkan/FrameGen/FrameGen.cpp
			GS/Renderers/Vulkan/FrameGen/FrameGenPacer.cpp
			GS/Renderers/Vulkan/FrameGen/LosslessDll.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgAlpha.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgBeta.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgChain.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgCommon.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgDelta.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgGamma.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgGenerate.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgMipmaps.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgShaders.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgTranslate.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgUtil.cpp
			GS/Renderers/Vulkan/FrameGen/LsfgVkCompat.cpp
		)
	endif()
	set_source_files_properties(GS/Renderers/Vulkan/GSLsfgLegacy.cpp PROPERTIES COMPILE_OPTIONS "-fexceptions" SKIP_PRECOMPILE_HEADERS ON)

	list(APPEND ecxGSHeaders
		GS/Renderers/Vulkan/GSDeviceVK.h
		GS/Renderers/Vulkan/GSLsfg.h
		GS/Renderers/Vulkan/GSTextureVK.h
		GS/Renderers/Vulkan/VKBakedShaderPack.h
		GS/Renderers/Vulkan/VKBuilders.h
		GS/Renderers/Vulkan/VKEntryPoints.h
		GS/Renderers/Vulkan/VKEntryPoints.inl
		GS/Renderers/Vulkan/VKCommandThread.h
		GS/Renderers/Vulkan/VKLoader.h
		GS/Renderers/Vulkan/VKLivePipelineCache.h
		GS/Renderers/Vulkan/VKShaderCache.h
		GS/Renderers/Vulkan/VKStreamBuffer.h
		GS/Renderers/Vulkan/VKSwapChain.h
		GS/Renderers/Vulkan/VulkanFeedbackPolicy.h
	)
	set(ECX_ANDROID_SHADERC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../3rdparty/shaderc")
	add_library(shaderc_static STATIC IMPORTED GLOBAL)
	set_target_properties(shaderc_static PROPERTIES
		IMPORTED_LOCATION "${ECX_ANDROID_SHADERC_DIR}/libs/system/${ANDROID_ABI}/libshaderc.a"
		INTERFACE_INCLUDE_DIRECTORIES "${ECX_ANDROID_SHADERC_DIR}/include"
	)
	target_link_libraries(ECX_FLAGS INTERFACE vulkan-headers shaderc_static)
endif()

list(APPEND ecxUSBSources
	USB/usb-eyetoy/cam-noop.cpp
)

# IPU sources
set(ecxIPUSources
	IPU/IPU.cpp
	IPU/IPU_Fifo.cpp
	IPU/IPUdma.cpp
)

set(ecxIPUSourcesUnshared
	IPU/IPU_MultiISA.cpp
	IPU/IPUdither.cpp
	IPU/yuv2rgb.cpp
)

# IPU headers
set(ecxIPUHeaders
	IPU/IPU.h
	IPU/IPU_Fifo.h
	IPU/IPU_MultiISA.h
	IPU/IPUdma.h
	IPU/mpeg2_vlc.h
	IPU/yuv2rgb.h
)

list(APPEND ecxGSSources ${ecxGSSourcesUnshared})
list(APPEND ecxIPUSources ${ecxIPUSourcesUnshared})
list(APPEND ecxSPU2Sources ${ecxSPU2SourcesUnshared})

# DebugTools sources
set(ecxDebugToolsSources
	DebugTools/DebugInterface.cpp
	DebugTools/DisassemblyManager.cpp
	DebugTools/ExpressionParser.cpp
	DebugTools/MIPSAnalyst.cpp
	DebugTools/MipsAssembler.cpp
	DebugTools/MipsAssemblerTables.cpp
	DebugTools/MipsStackWalk.cpp
	DebugTools/Breakpoints.cpp
	DebugTools/SymbolGuardian.cpp
	DebugTools/SymbolImporter.cpp
	DebugTools/DisR3000A.cpp
	DebugTools/DisR5900asm.cpp
	DebugTools/DisVU0Micro.cpp
	DebugTools/DisVU1Micro.cpp
	DebugTools/BiosDebugData.cpp)

# DebugTools headers
set(ecxDebugToolsHeaders
	DebugTools/DebugInterface.h
	DebugTools/DisassemblyManager.h
	DebugTools/ExpressionParser.h
	DebugTools/MIPSAnalyst.h
	DebugTools/MipsAssembler.h
	DebugTools/MipsAssemblerTables.h
	DebugTools/MipsStackWalk.h
	DebugTools/Breakpoints.h
	DebugTools/SymbolGuardian.h
	DebugTools/SymbolImporter.h
	DebugTools/Debug.h
	DebugTools/DisASM.h
	DebugTools/DisVUmicro.h
	DebugTools/DisVUops.h
	DebugTools/BiosDebugData.h)

set(ecxHostSources
	Host/AudioStream.cpp
	Host/CubebAudioStream.cpp)

set(ecxHostHeaders
	Host/AudioStream.h
	Host/AudioStreamTypes.h)

set(ecxImGuiSources
	ImGui/FullscreenUI.cpp
	ImGui/FullscreenUI_Settings.cpp
	ImGui/ImGuiFullscreen.cpp
	ImGui/ImGuiManager.cpp
	ImGui/ImGuiOverlays.cpp
)

set(ecxImGuiHeaders
	ImGui/FullscreenUI.h
	ImGui/FullscreenUI_Internal.h
	ImGui/ImGuiAnimated.h
	ImGui/ImGuiFullscreen.h
	ImGui/ImGuiManager.h
	ImGui/ImGuiOverlays.h
)

set(ecxInputSources
	Input/InputManager.cpp
	Input/InputSource.cpp
)
set(ecxInputHeaders
	Input/InputManager.h
	Input/InputSource.h
	Input/SDLInputSource.h
)

# ps2 sources
set(ecxps2Sources
	ps2/BiosTools.cpp
	ps2/pgif.cpp
	ps2/Iop/IopHwRead.cpp
	ps2/Iop/IopHwWrite.cpp
	ps2/Iop/PsxBios.cpp)

# ps2 headers
set(ecxps2Headers
	ps2/BiosTools.h
	ps2/eeHwTraceLog.inl
	ps2/pgif.h
	ps2/HwInternal.h
	ps2/Iop/IopHw_Internal.h)

# Recording sources
set(rec_src "Recording")
set(rec_vp_src "${rec_src}/VirtualPad")
set(ecxRecordingSources
	${rec_src}/InputRecording.cpp
	${rec_src}/InputRecordingControls.cpp
	${rec_src}/InputRecordingFile.cpp
	${rec_src}/PadData.cpp
	${rec_src}/Utilities/InputRecordingLogger.cpp
)

# Recording headers
set(ecxRecordingHeaders
	${rec_src}/InputRecording.h
	${rec_src}/InputRecordingControls.h
	${rec_src}/InputRecordingFile.h
	${rec_src}/PadData.h
	${rec_src}/Utilities/InputRecordingLogger.h
)

# JIT recompiler sources
set(ecxJitSources
	ir/Ir.cpp
	ir/IrPrint.cpp
	ir/IrVerify.cpp
	arm64/ee/EeIrLifter-arm64.cpp
	arm64/ir/IrLower-arm64.cpp
	arm64/ee/BaseblockEx-arm64.cpp
	arm64/ee/EeBlockList-arm64.cpp
	arm64/ee/iCOP0-arm64.cpp
	arm64/ee/iCore-arm64.cpp
	arm64/ee/iFPU-arm64.cpp
	arm64/ee/iFPUd-arm64.cpp
	arm64/ee/EeWaitLoop.cpp
	arm64/ee/iMMI-arm64.cpp
	arm64/iop/IopIrLifter-arm64.cpp
	arm64/iop/iR3000A-arm64.cpp
	arm64/iop/iR3000Atables-arm64.cpp
	arm64/ee/iR5900Analysis-arm64.cpp
	arm64/ee/iR5900Misc-arm64.cpp
	arm64/ee/EERegisterAllocator-arm64.cpp
	arm64/ee/iR5900-arm64.cpp
	arm64/ee/iR5900Arit-arm64.cpp
	arm64/ee/iR5900AritImm-arm64.cpp
	arm64/ee/iR5900Branch-arm64.cpp
	arm64/ee/iR5900Jump-arm64.cpp
	arm64/ee/iR5900LoadStore-arm64.cpp
	arm64/ee/iR5900Move-arm64.cpp
	arm64/ee/iR5900MultDiv-arm64.cpp
	arm64/ee/iR5900Shift-arm64.cpp
	arm64/ee/iR5900Templates-arm64.cpp
	arm64/ee/recVTLB-arm64.cpp
	)

# JIT recompiler headers
set(ecxJitHeaders
	ir/Ir.h
	arm64/ee/EeIrLifter-arm64.h
	arm64/ee/EeIrLower-arm64.h
	arm64/ir/IrLower-arm64.h
	arm64/ee/BaseblockEx-arm64.h
	arm64/ee/iCOP0-arm64.h
	arm64/ee/iCore-arm64.h
	arm64/ee/iFPU-arm64.h
	arm64/ee/iMMI-arm64.h
	arm64/iop/IopIrLifter-arm64.h
	arm64/iop/iR3000A-arm64.h
	arm64/ee/iR5900Arit-arm64.h
	arm64/ee/iR5900AritImm-arm64.h
	arm64/ee/iR5900Branch-arm64.h
	arm64/ee/iR5900-arm64.h
	arm64/ee/iR5900Analysis-arm64.h
	arm64/ee/iR5900Jump-arm64.h
	arm64/ee/iR5900LoadStore-arm64.h
	arm64/ee/iR5900Move-arm64.h
	arm64/ee/iR5900MultDiv-arm64.h
	arm64/ee/iR5900Shift-arm64.h
	arm64/vu/microVU_Alloc-arm64.inl
	arm64/vu/microVU_Analyze-arm64.inl
	arm64/vu/microVU_Branch-arm64.inl
	arm64/vu/microVU_Compile-arm64.inl
	arm64/vu/microVU-arm64.cpp
	arm64/vuaot/VuAotDecode.cpp
	arm64/vuaot/VuAotPipe.cpp
	arm64/vuaot/VuAotGraph.cpp
	arm64/vuaot/VuAotIR.cpp
	arm64/vuaot/VuAotMvuTrace.cpp
	arm64/vuaot/VuAotOaknut.cpp
	arm64/vuaot/VuAotLower.cpp
	arm64/vuaot/VuAotRegion.cpp
	arm64/vuaot/VuAotBackground.cpp
	arm64/vuaot/VuAotTier.cpp
	arm64/vuaot/VuAotPersist.cpp
	arm64/vu/microVU_Execute-arm64.inl
	arm64/vu/microVU_Flags-arm64.inl
	arm64/vu/microVU-arm64.h
	arm64/vu/microVU_IR-arm64.h
	arm64/vu/microVU_Lower-arm64.inl
	arm64/vu/microVU_Macro-arm64.inl
	arm64/vu/microVU_Misc-arm64.h
	arm64/vu/microVU_Misc-arm64.inl
	arm64/vu/microVU_Tables-arm64.inl
	arm64/vu/microVU_Upper-arm64.inl
	arm64/ee/R5900_Profiler-arm64.h
	HangTrace.cpp
	HangTrace.h
	JitProfiler.cpp
	JitProfiler.h
	)

# ARM64
set(ecxarm64Sources
	arm64/OaknutHelpers-arm64.cpp
	arm64/vu/Vif_Dynarec-arm64.cpp
	arm64/vu/Vif_UnpackNEON-arm64.cpp
	)

set(ecxarm64Headers
	arm64/OaknutHelpers-arm64.h
	arm64/cpuRegistersPack-arm64.h
	arm64/vu/ShuffleLanes-arm64.h
	)

# These ones benefit a lot from LTO
set(ecxLTOSources
	${ecxSources}
	${ecxHeaders}
	${ecxIPUSources}
	${ecxIPUHeaders}
	${ecxSPU2Sources}
	${ecxSPU2Headers}
	${ecxGSSources}
	${ecxGSHeaders}
)

list(APPEND ecxLTOSources
	${ecxarm64Sources}
	${ecxarm64Headers}
	${ecxJitSources}
	${ecxJitHeaders}
)

if(LTO_ECX_CORE)
	add_library(ECX_LTO ${ecxLTOSources})
	target_link_libraries(ECX_LTO PRIVATE ECX_FLAGS)
	target_link_libraries(ECX PRIVATE ECX_LTO)
	set_target_properties(ECX_LTO PROPERTIES INTERPROCEDURAL_OPTIMIZATION true)
	set_property(TARGET ECX_LTO PROPERTY CXX_STANDARD 20)
	set_property(TARGET ECX_LTO PROPERTY CXX_STANDARD_REQUIRED ON)
else()
	target_sources(ECX PRIVATE ${ecxLTOSources})
endif()

# common Sources
target_sources(ECX PRIVATE
	${ecxCDVDSources}
	${ecxCDVDHeaders}
	${ecxDEV9Sources}
	${ecxDEV9Headers}
	${ecxPADHeaders}
	${ecxPADSources}
	${ecxRecordingSources}
	${ecxDebugToolsSources}
	${ecxDebugToolsHeaders}
	${ecxHostSources}
	${ecxHostHeaders}
	${ecxImGuiSources}
	${ecxImGuiHeaders}
	${ecxInputSources}
	${ecxInputHeaders}
	${ecxps2Sources}
	${ecxps2Headers}
)

target_sources(ECX PRIVATE ${ecxUSBSources} ${ecxUSBHeaders})

target_link_libraries(ECX_FLAGS INTERFACE
	common
	imgui
	fmt::fmt
	libchdr
	libzip::zip
	cpuinfo
	cubeb
	rcheevos
	discord-rpc
	simpleini
	freesurround
	Freetype::Freetype
	SDL3::SDL3
	ZLIB::ZLIB
	LZ4::LZ4
	SoundTouch::SoundTouch
	PNG::PNG
	LZMA::LZMA
	Zstd::Zstd
	demanglegnu
	ccc
	plutovg::plutovg
	plutosvg::plutosvg
	${LIBC_LIBRARIES}
)

target_link_libraries(ECX_FLAGS INTERFACE
	PCAP::PCAP
)

# additonal include directories
target_include_directories(ECX_FLAGS INTERFACE
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_BINARY_DIR}/ecx"
	"${CMAKE_BINARY_DIR}/common/include"
	"${FFMPEG_INCLUDE_DIRS}"
)

if(COMMAND target_precompile_headers)
	message("Using precompiled headers.")
	target_precompile_headers(ECX_FLAGS INTERFACE PrecompiledHeader.h)
endif()

set_target_properties(ECX PROPERTIES
	OUTPUT_NAME ecx
)

# Content identity for shader/pipeline packs, including uncommitted GS/shader changes.
target_sources(ECX PRIVATE GS/GSCacheFile.cpp GS/GSCacheFile.h GS/GSCompileStats.h)
set(EMUCOREX_GS_CACHE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
file(GLOB_RECURSE EMUCOREX_GS_CACHE_INPUTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/GS/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/GS/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/GS/*.inl"
    "${EMUCOREX_GS_CACHE_ROOT}/bin/resources/shaders/*")
list(APPEND EMUCOREX_GS_CACHE_INPUTS "${CMAKE_CURRENT_SOURCE_DIR}/ShaderCacheVersion.h")
list(SORT EMUCOREX_GS_CACHE_INPUTS)
set(EMUCOREX_GS_CACHE_ID_DIR "${CMAKE_CURRENT_BINARY_DIR}/gs_cache_id")
file(MAKE_DIRECTORY "${EMUCOREX_GS_CACHE_ID_DIR}")
set(EMUCOREX_GS_CACHE_INPUT_LIST "")
foreach(input IN LISTS EMUCOREX_GS_CACHE_INPUTS)
    file(RELATIVE_PATH relative "${EMUCOREX_GS_CACHE_ROOT}" "${input}")
    string(APPEND EMUCOREX_GS_CACHE_INPUT_LIST "${relative}\n")
endforeach()
file(GENERATE OUTPUT "${EMUCOREX_GS_CACHE_ID_DIR}/inputs.list" CONTENT "${EMUCOREX_GS_CACHE_INPUT_LIST}")
add_custom_command(OUTPUT "${EMUCOREX_GS_CACHE_ID_DIR}/gs_cache_build_id.h"
    COMMAND ${CMAKE_COMMAND} -DOUT=${EMUCOREX_GS_CACHE_ID_DIR}/gs_cache_build_id.h
        -DROOT=${EMUCOREX_GS_CACHE_ROOT} -DLIST=${EMUCOREX_GS_CACHE_ID_DIR}/inputs.list
        -P "${EMUCOREX_GS_CACHE_ROOT}/cmake/GSCacheBuildId.cmake"
    DEPENDS ${EMUCOREX_GS_CACHE_INPUTS} "${EMUCOREX_GS_CACHE_ID_DIR}/inputs.list"
        "${EMUCOREX_GS_CACHE_ROOT}/cmake/GSCacheBuildId.cmake" VERBATIM)
target_sources(ECX PRIVATE "${EMUCOREX_GS_CACHE_ID_DIR}/gs_cache_build_id.h")
set_source_files_properties(GS/GSCacheFile.cpp PROPERTIES
    OBJECT_DEPENDS "${EMUCOREX_GS_CACHE_ID_DIR}/gs_cache_build_id.h"
    INCLUDE_DIRECTORIES "${EMUCOREX_GS_CACHE_ID_DIR}")

# Scalar and NEON RAISR paths perform the same explicitly fused operations.
# Prevent the target-wide contraction setting from adding other FMAs on GCC.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(GS/Renderers/HW/GSTextureUpscaler.cpp PROPERTIES
        COMPILE_OPTIONS "-ffp-contract=off")
endif()
