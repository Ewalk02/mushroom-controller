#pragma once

/*
 * ECDSA P-256 public key used to verify GitHub and microSD update manifests.
 * The matching private key stays off the device and out of this repository.
 */
static const char OTA_MANIFEST_PUBKEY_PEM[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEub1TXHtOibqg8XfufpJHujZ4lPq4\n"
    "o1ytWVibAOdK3XaRL9k7xOYGI9Zgn7+tpw1xbxDj4p/HAv4Y6N1w8InjIw==\n"
    "-----END PUBLIC KEY-----\n";
