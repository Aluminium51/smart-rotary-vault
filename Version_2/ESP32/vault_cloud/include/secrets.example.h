// Copy this file to secrets.h (same folder) and fill in your values.
// secrets.h is git-ignored; never commit real credentials.
#pragma once

// 2.4 GHz WPA2/WPA3-Personal network (e.g. a phone hotspot). No captive portals.
#define WIFI_SSID "your-ssid"
#define WIFI_PASSWORD "your-password"

// Firebase console > Project settings > General > Web API Key.
#define FIREBASE_API_KEY "your-web-api-key"

// Realtime Database host only: no "https://", no trailing "/".
// e.g. "my-project-default-rtdb.asia-southeast1.firebasedatabase.app"
#define FIREBASE_DB_HOST "your-project-default-rtdb.asia-southeast1.firebasedatabase.app"

// The DEVICE account created in Firebase Authentication (not an admin account).
#define DEVICE_EMAIL "vault-01-device@your-domain.example"
#define DEVICE_PASSWORD "a-long-random-password"

// Must match devices/<device uid> in the database and VAULT_ID in the web app.
#define VAULT_ID "vault-01"
