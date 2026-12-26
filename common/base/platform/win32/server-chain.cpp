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

// For the time limit in CERT_CHAIN_PARA.
#define CERT_CHAIN_PARA_HAS_EXTRA_FIELDS

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cstring>

#include <wincrypt.h>

namespace platform {

bool canCheckServerChain() { return true; }

bool checkServerChain(const std::vector<std::vector<uint8_t>> &chain,
                      const std::string &host, int timeoutMilliseconds,
                      std::string &error) {
  // The chain and the store have the certificates that they use.
  const HCERTSTORE store =
      CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
  PCCERT_CONTEXT leaf = nullptr;
  PCCERT_CHAIN_CONTEXT result = nullptr;
  DWORD status = static_cast<DWORD>(CERT_E_CHAINING);
  error = "cannot read the certificates of the server";

  for (const std::vector<uint8_t> &certificate : chain) {
    if (store)
      CertAddEncodedCertificateToStore(
          store, X509_ASN_ENCODING, certificate.data(),
          static_cast<DWORD>(certificate.size()), CERT_STORE_ADD_ALWAYS,
          leaf ? nullptr : &leaf);

    if (!leaf)
      break;
  }

  if (leaf) {
    char serverAuth[] = szOID_PKIX_KP_SERVER_AUTH;
    LPSTR usages[] = {serverAuth};
    CERT_CHAIN_PARA parameters;
    memset(&parameters, 0, sizeof(parameters));
    parameters.cbSize = sizeof(parameters);
    parameters.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
    parameters.RequestedUsage.Usage.cUsageIdentifier = 1;
    parameters.RequestedUsage.Usage.rgpszUsageIdentifier = usages;
    // 0 stands for the default of the system.
    parameters.dwUrlRetrievalTimeout =
        static_cast<DWORD>(timeoutMilliseconds > 0 ? timeoutMilliseconds : 1);

    if (CertGetCertificateChain(nullptr, leaf, nullptr, store, &parameters, 0,
                                nullptr, &result)) {
      // The caller allows only ASCII names.
      std::wstring name(host.begin(), host.end());
      HTTPSPolicyCallbackData ssl;
      memset(&ssl, 0, sizeof(ssl));
      ssl.cbStruct = sizeof(ssl);
      ssl.dwAuthType = AUTHTYPE_SERVER;
      ssl.pwszServerName = &name[0];
      CERT_CHAIN_POLICY_PARA policy;
      memset(&policy, 0, sizeof(policy));
      policy.cbSize = sizeof(policy);
      policy.pvExtraPolicyPara = &ssl;
      CERT_CHAIN_POLICY_STATUS outcome;
      memset(&outcome, 0, sizeof(outcome));
      outcome.cbSize = sizeof(outcome);

      if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, result,
                                           &policy, &outcome))
        status = outcome.dwError;
    }

    if (status == static_cast<DWORD>(CERT_E_CN_NO_MATCH))
      error = "it is not for the host";
    else if (status == static_cast<DWORD>(CERT_E_EXPIRED))
      error = "it has expired";
    else if (status == static_cast<DWORD>(CERT_E_UNTRUSTEDROOT))
      error = "Windows does not trust its root certificate";
    else if (status != 0)
      error = "Windows refuses it (error " + std::to_string(status) + ")";
  }

  if (result)
    CertFreeCertificateChain(result);

  if (leaf)
    CertFreeCertificateContext(leaf);

  if (store)
    CertCloseStore(store, 0);

  if (!leaf || status != 0)
    return false;

  error.clear();
  return true;
}

} // namespace platform
