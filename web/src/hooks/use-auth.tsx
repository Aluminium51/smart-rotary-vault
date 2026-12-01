"use client";

import { createContext, useContext, useEffect, useState } from "react";
import { onAuthStateChanged, signOut as firebaseSignOut, type User } from "firebase/auth";
import { firebaseConfigured, getFirebase } from "@/lib/firebase";
import { subscribeAdminFlag } from "@/services/vault-service";

export type AuthState =
  | { status: "loading" }
  | { status: "not-configured" }
  | { status: "signed-out" }
  | { status: "not-admin"; user: User }
  | { status: "admin"; user: User }
  | { status: "error"; message: string };

interface AuthContextValue {
  auth: AuthState;
  signOut: () => Promise<void>;
}

const AuthContext = createContext<AuthContextValue | null>(null);
const ADMIN_CHECK_TIMEOUT_MS = 10_000;

export function AuthProvider({ children }: Readonly<{ children: React.ReactNode }>) {
  const [auth, setAuth] = useState<AuthState>(firebaseConfigured ? { status: "loading" } : { status: "not-configured" });

  useEffect(() => {
    if (!firebaseConfigured) return;
    const { auth: firebaseAuth, db } = getFirebase();
    let stopAdmin: (() => void) | null = null;
    let timer: number | undefined;
    const stopAuth = onAuthStateChanged(firebaseAuth, (user) => {
      stopAdmin?.();
      stopAdmin = null;
      window.clearTimeout(timer);
      if (!user) {
        setAuth({ status: "signed-out" });
        return;
      }
      setAuth({ status: "loading" });
      // A wrong database URL never answers (no error either): don't wait forever.
      timer = window.setTimeout(() => setAuth({
        status: "error",
        message: "No answer from the Realtime Database after 10 s. Check NEXT_PUBLIC_FIREBASE_DATABASE_URL in web/.env.local "
          + "(must match the URL at the top of Realtime Database → Data), then restart pnpm dev. Browser console (F12) shows details.",
      }), ADMIN_CHECK_TIMEOUT_MS);
      stopAdmin = subscribeAdminFlag(db, user.uid,
        (isAdmin) => {
          window.clearTimeout(timer);
          setAuth(isAdmin ? { status: "admin", user } : { status: "not-admin", user });
        },
        () => {
          window.clearTimeout(timer);
          setAuth({ status: "not-admin", user });
        });
    }, (error) => setAuth({ status: "error", message: error.message }));
    return () => {
      window.clearTimeout(timer);
      stopAdmin?.();
      stopAuth();
    };
  }, []);

  async function signOut() {
    if (firebaseConfigured) await firebaseSignOut(getFirebase().auth);
  }

  return <AuthContext.Provider value={{ auth, signOut }}>{children}</AuthContext.Provider>;
}

export function useAuth(): AuthContextValue {
  const value = useContext(AuthContext);
  if (!value) throw new Error("AuthProvider is missing.");
  return value;
}
