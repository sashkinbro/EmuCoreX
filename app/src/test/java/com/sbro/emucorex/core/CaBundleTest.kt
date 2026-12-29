package com.sbro.emucorex.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.security.KeyStore
import java.security.cert.CertificateFactory
import java.security.cert.X509Certificate
import javax.net.ssl.TrustManagerFactory
import javax.net.ssl.X509TrustManager

/** The file of certificates the core's downloads trust, written at every start. */
class CaBundleTest {
    private val roots: List<X509Certificate> = TrustManagerFactory
        .getInstance(TrustManagerFactory.getDefaultAlgorithm())
        .apply { init(null as KeyStore?) }
        .trustManagers.filterIsInstance<X509TrustManager>().first().acceptedIssuers.toList()

    private fun read(bundle: String): List<X509Certificate> = CertificateFactory.getInstance("X.509")
        .generateCertificates(bundle.byteInputStream()).map { it as X509Certificate }

    @Test
    fun `every certificate gets into the file once and in order`() {
        assertTrue(roots.size > 10)
        assertEquals(roots.distinct(), read(pemBundleOf(roots + roots.take(5))))
    }

    @Test
    fun `without certificates there is nothing to write`() {
        assertEquals("", pemBundleOf(emptyList()))
    }
}
