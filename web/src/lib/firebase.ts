/* Firebase client SDK (browser). Only public configuration lives here.
 * NEXT_PUBLIC_* values must be referenced literally so Next.js inlines them. */
import { getApp, getApps, initializeApp, type FirebaseOptions } from "firebase/app";
import { getAuth, type Auth } from "firebase/auth";
import { getDatabase, type Database } from "firebase/database";

const config: FirebaseOptions = {
  apiKey: process.env.NEXT_PUBLIC_FIREBASE_API_KEY,
  authDomain: process.env.NEXT_PUBLIC_FIREBASE_AUTH_DOMAIN,
  databaseURL: process.env.NEXT_PUBLIC_FIREBASE_DATABASE_URL,
  projectId: process.env.NEXT_PUBLIC_FIREBASE_PROJECT_ID,
  appId: process.env.NEXT_PUBLIC_FIREBASE_APP_ID,
};

export const firebaseConfigured = Boolean(config.apiKey && config.authDomain && config.databaseURL && config.projectId);

let clients: { auth: Auth; db: Database } | null = null;

/** Call only in the browser (effects / event handlers). */
export function getFirebase(): { auth: Auth; db: Database } {
  if (!firebaseConfigured) {
    throw new Error("Firebase is not configured. Copy web/.env.example to web/.env.local and fill it in.");
  }
  if (!clients) {
    const app = getApps().length > 0 ? getApp() : initializeApp(config);
    clients = { auth: getAuth(app), db: getDatabase(app) };
  }
  return clients;
}
