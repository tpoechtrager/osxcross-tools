#!/usr/bin/env python3
# Writes a provisioning profile in the format of Apple's: a property list
# in a CMS SignedData (RFC 5652) with the list as its content, signed with
# the openssl tool. The tests and macos-check.sh use it with the test PKI
# of mkpki.sh; Apple's devices and tools do not accept such a profile.
#
#   mkprofile.py --out FILE --signer IDENTITY.pem --team TEAM
#                --app-id BUNDLE_ID [--platform iOS|OSX|tvOS|watchOS|xrOS]...
#                [--prefix PREFIX] [--uuid UUID] [--created DAYS_AGO]
#                [--managed] [--drop KEY]...
#                [--certificate CERT.pem]... [--device UDID]...
#                [--all-devices] [--development] [--days N]
#                [--entitlement KEY=VALUE]... [--name NAME]
#
# --signer is a PEM file with the private key and the certificates, the
# signer first. --certificate adds a developer certificate. --device adds
# a device (a development or ad hoc profile); --all-devices sets
# ProvisionsAllDevices (an enterprise profile); without both, the profile
# is one for an app store. --development sets get-task-allow. A negative
# --days gives an expired profile. --entitlement adds or replaces an
# entitlement: "true" and "false" become booleans, "a,b" with a comma an
# array, everything else a string. --prefix is the application identifier
# prefix if it is not the team. --days counts from the creation date, which
# --created moves into the past. --drop leaves out an entitlement or a key
# of the profile.

import argparse
import datetime
import os
import plistlib
import ssl
import subprocess
import sys
import tempfile
import uuid


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    parser.add_argument("--signer", required=True)
    parser.add_argument("--team", required=True)
    parser.add_argument("--app-id", required=True)
    parser.add_argument("--platform", action="append")
    parser.add_argument("--prefix")
    parser.add_argument("--uuid")
    parser.add_argument("--created", type=int, default=0)
    parser.add_argument("--managed", action="store_true")
    parser.add_argument("--drop", action="append", default=[])
    parser.add_argument("--certificate", action="append", default=[])
    parser.add_argument("--device", action="append", default=[])
    parser.add_argument("--all-devices", action="store_true")
    parser.add_argument("--development", action="store_true")
    parser.add_argument("--days", type=int, default=365)
    parser.add_argument("--entitlement", action="append", default=[])
    parser.add_argument("--name")
    parser.add_argument("--openssl", default="openssl")
    args = parser.parse_args()

    team = args.team
    prefix = args.prefix or team
    application_id = prefix + "." + args.app_id
    platforms = args.platform or ["iOS"]
    macos = "OSX" in platforms
    entitlements = {}

    if macos:
        entitlements["com.apple.application-identifier"] = application_id
    else:
        entitlements["application-identifier"] = application_id
        entitlements["keychain-access-groups"] = [prefix + ".*"]

    entitlements["com.apple.developer.team-identifier"] = team
    entitlements["get-task-allow"] = args.development

    for entry in args.entitlement:
        key, _, value = entry.partition("=")
        if value in ("true", "false"):
            entitlements[key] = value == "true"
        elif "," in value:
            entitlements[key] = [v for v in value.split(",") if v]
        else:
            entitlements[key] = value

    certificates = []
    for path in args.certificate:
        with open(path) as f:
            certificates.append(ssl.PEM_cert_to_DER_cert(f.read()))

    now = datetime.datetime.now(datetime.timezone.utc).replace(
        microsecond=0, tzinfo=None) - datetime.timedelta(days=args.created)
    name = args.name or "Test profile for " + args.app_id
    profile = {
        "AppIDName": "Test " + args.app_id,
        "ApplicationIdentifierPrefix": [prefix],
        "CreationDate": now,
        "Platform": platforms,
        "IsXcodeManaged": args.managed,
        "DeveloperCertificates": certificates,
        "Entitlements": entitlements,
        "ExpirationDate": now + datetime.timedelta(days=args.days),
        "Name": name,
        "TeamIdentifier": [team],
        "TeamName": "Test Org",
        "TimeToLive": args.days,
        "UUID": args.uuid or str(uuid.uuid4()).upper(),
        "Version": 1,
    }

    if args.device:
        profile["ProvisionedDevices"] = args.device
    if args.all_devices:
        profile["ProvisionsAllDevices"] = True

    for key in args.drop:
        profile.pop(key, None)
        entitlements.pop(key, None)

    with tempfile.TemporaryDirectory() as tmp:
        content = os.path.join(tmp, "profile.plist")
        with open(content, "wb") as f:
            plistlib.dump(profile, f, fmt=plistlib.FMT_XML)
        # The issuers of the signer: LibreSSL refuses the signer's own
        # certificate a second time.
        with open(args.signer) as f:
            certificates = f.read().split("-----BEGIN CERTIFICATE-----")[2:]
        chain = os.path.join(tmp, "chain.pem")
        with open(chain, "w") as f:
            f.write("".join("-----BEGIN CERTIFICATE-----" + c
                            for c in certificates))
        subprocess.run([args.openssl, "cms", "-sign", "-nodetach", "-binary",
                        "-md", "sha256", "-outform", "DER",
                        "-signer", args.signer, "-inkey", args.signer,
                        "-certfile", chain, "-in", content,
                        "-out", args.out], check=True)


if __name__ == "__main__":
    main()
