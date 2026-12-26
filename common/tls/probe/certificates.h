/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_TLS_PROBE_CERTIFICATES_H
#define OSXCROSS_COMMON_TLS_PROBE_CERTIFICATES_H

// Certificates for the test program, made with the openssl tool: P-256 keys,
// valid from 2000 until 9999, so that the test never starts to fail.

namespace tls {
namespace probe {

// A root and the certificate that it issued for "probe.example".
const char *const Root =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBXDCCAQOgAwIBAgIBATAKBggqhkjOPQQDAjAVMRMwEQYDVQQDDApwcm9iZSBy\n"
    "b290MCAXDTAwMDEwMTAwMDAwMFoYDzk5OTkxMjMxMjM1OTU5WjAVMRMwEQYDVQQD\n"
    "DApwcm9iZSByb290MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEsMwymIAX1JjO\n"
    "Hc8FEEKxG1YhmxCLTwQmLupa7vmaNwLaMKpPgNK5m769bjbvRiMz9UF49kijQ48Y\n"
    "6Jhm9uE7taNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAgQwHQYD\n"
    "VR0OBBYEFITu8vQZs61g+GAXyJoEFmt54nRWMAoGCCqGSM49BAMCA0cAMEQCIHw7\n"
    "cuOJ9zc/R0Og4hrvYK60Npt2R2NWreVRbOuKiQ3HAiBZWp/82iDlZdjMncl/WPLc\n"
    "K5WG40SjvnUe3FDvP429OA==\n"
    "-----END CERTIFICATE-----\n";

const char *const Certificate =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBajCCARCgAwIBAgIBAzAKBggqhkjOPQQDAjAVMRMwEQYDVQQDDApwcm9iZSBy\n"
    "b290MCAXDTAwMDEwMTAwMDAwMFoYDzk5OTkxMjMxMjM1OTU5WjAVMRMwEQYDVQQD\n"
    "DApwcm9iZSBsZWFmMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAENcrOj7zqHz6H\n"
    "h/JVfNoPzpvunUf7z8OUUuEfvKKE18Gc/S2RqMptba3R5lqhC0sHYcggGT6CSrAC\n"
    "X80Dk/C7EKNPME0wDAYDVR0TAQH/BAIwADAOBgNVHQ8BAf8EBAMCB4AwEwYDVR0l\n"
    "BAwwCgYIKwYBBQUHAwEwGAYDVR0RBBEwD4INcHJvYmUuZXhhbXBsZTAKBggqhkjO\n"
    "PQQDAgNIADBFAiBJ4Y+lqRTEfFNFlWNnH2Ap214rPd2/Tx+wqYnZ617cLwIhALUY\n"
    "X7J99XGYairVq+fenRUv1L2pJiTK4OcggU1EFm+2\n"
    "-----END CERTIFICATE-----\n";

const char *const Key =
    "-----BEGIN PRIVATE KEY-----\n"
    "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgrAhMgk59UIMtTE6U\n"
    "sDOmysEBczSx3jJRzMea+00WoGmhRANCAAQ1ys6PvOofPoeH8lV82g/Om+6dR/vP\n"
    "w5RS4R+8ooTXwZz9LZGoym1trdHmWqELSwdhyCAZPoJKsAJfzQOT8LsQ\n"
    "-----END PRIVATE KEY-----\n";

// A root that issued nothing.
const char *const OtherRoot =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBYDCCAQWgAwIBAgIBAjAKBggqhkjOPQQDAjAWMRQwEgYDVQQDDAtwcm9iZSBv\n"
    "dGhlcjAgFw0wMDAxMDEwMDAwMDBaGA85OTk5MTIzMTIzNTk1OVowFjEUMBIGA1UE\n"
    "AwwLcHJvYmUgb3RoZXIwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAASDTd15n3dW\n"
    "m7YacWIdcxRxCHYZI5QyVn2TJO6UX6w1VmXXKwz02MIgUrss4fMWurjSBe6NEr1z\n"
    "ORdczKTCWnV9o0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwICBDAd\n"
    "BgNVHQ4EFgQUXw3vMYuwTUt46Ei4aVJNmoCSy/AwCgYIKoZIzj0EAwIDSQAwRgIh\n"
    "AOPfUtG5v5dfNaBCKknLcIcmBaRgd77PJW8CRXHFRYbKAiEA9OL4EVnhbtZgLaL+\n"
    "egmGchNohE8BdsBGPyNnbgtliFE=\n"
    "-----END CERTIFICATE-----\n";

} // namespace probe
} // namespace tls

#endif // OSXCROSS_COMMON_TLS_PROBE_CERTIFICATES_H
