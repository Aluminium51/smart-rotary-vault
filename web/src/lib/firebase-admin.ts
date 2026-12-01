/* Firebase Admin SDK (server only). Holds the service-account credential:
 * never import this from a Client Component. */
import "server-only";
import { cert, getApps, initializeApp } from "firebase-admin/app";
import { getAuth, type Auth } from "firebase-admin/auth";
import { getDatabase, type Database } from "firebase-admin/database";

const APP_NAME = "vault-admin";

export class AdminConfigError extends Error {}

export function getAdmin(): { auth: Auth; db: Database } {
  const projectId = process.env.FIREBASE_PROJECT_ID;
  const clientEmail = process.env.FIREBASE_CLIENT_EMAIL;
  const privateKey = process.env.FIREBASE_PRIVATE_KEY?.replace(/\\n/g, "\n");
  const databaseURL = process.env.FIREBASE_DATABASE_URL ?? process.env.NEXT_PUBLIC_FIREBASE_DATABASE_URL;
  if (!projectId || !clientEmail || !privateKey || !databaseURL) {
    throw new AdminConfigError("Missing FIREBASE_PROJECT_ID, FIREBASE_CLIENT_EMAIL, FIREBASE_PRIVATE_KEY or FIREBASE_DATABASE_URL.");
  }
  if (!privateKey.includes("-----BEGIN PRIVATE KEY-----") || !privateKey.includes("-----END PRIVATE KEY-----")) {
    throw new AdminConfigError(
      "FIREBASE_PRIVATE_KEY is incomplete. Paste the whole \"private_key\" value from the service-account JSON, "
      + "including -----BEGIN PRIVATE KEY----- and -----END PRIVATE KEY-----, on one line inside double quotes.");
  }
  const app = getApps().find((existing) => existing.name === APP_NAME)
    ?? initializeApp({ credential: cert({ projectId, clientEmail, privateKey }), databaseURL }, APP_NAME);
  return { auth: getAuth(app), db: getDatabase(app) };
}
