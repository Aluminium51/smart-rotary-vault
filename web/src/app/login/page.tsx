"use client";

import { useState, type FormEvent } from "react";
import { useRouter } from "next/navigation";
import { FirebaseError } from "firebase/app";
import { signInWithEmailAndPassword } from "firebase/auth";
import { Eye, EyeOff, LockKeyhole } from "lucide-react";
import { Button } from "@/components/ui/button";
import { firebaseConfigured, getFirebase } from "@/lib/firebase";

function loginMessage(error: unknown): string {
  if (error instanceof FirebaseError) {
    switch (error.code) {
      case "auth/invalid-credential":
      case "auth/wrong-password":
      case "auth/user-not-found":
      case "auth/invalid-email":
        return "Access denied. Check the email and password.";
      case "auth/too-many-requests":
        return "Too many attempts. Try again later.";
      case "auth/network-request-failed":
        return "Network error. Check the connection.";
      default:
        return `Sign-in failed (${error.code}).`;
    }
  }
  return "Sign-in failed.";
}

export default function LoginPage() {
  const router = useRouter();
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState("");
  const [showPassword, setShowPassword] = useState(false);

  async function signIn(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    setError("");
    if (!firebaseConfigured) {
      setError("Firebase is not configured. Copy web/.env.example to web/.env.local.");
      return;
    }
    setLoading(true);
    try {
      await signInWithEmailAndPassword(getFirebase().auth, email.trim(), password);
      router.push("/dashboard");
    } catch (cause) {
      setError(loginMessage(cause));
      setLoading(false);
    }
  }

  return (
    <main className="grid min-h-dvh lg:grid-cols-[minmax(0,3fr)_minmax(400px,2fr)]">
      <section className="flex min-h-[250px] flex-col justify-between border-b hairline p-6 sm:p-10 lg:border-r lg:border-b-0 lg:p-14">
        <div className="flex items-center gap-3 text-xs uppercase tracking-[.1em]">
          <span className="flex size-9 items-center justify-center border border-white/40"><LockKeyhole size={18} aria-hidden="true" /></span>
          SRV / CONTROL
        </div>
        <div className="max-w-3xl py-12">
          <p className="technical-label mb-5">Security system / Rev. 02<br />STM32 + ESP32-S3 + Firebase<br />Local authentication / Remote monitoring</p>
          <h1 className="text-[clamp(2.5rem,6vw,5.5rem)] leading-[1.05] tracking-[-.08em]">SMART ROTARY<br />& TAMPER VAULT</h1>
          <p className="mt-6 max-w-md text-sm leading-6 text-muted">
            Live security telemetry and authorized remote administration. Physical access is decided by the vault controller only.
          </p>
        </div>
        <p className="technical-label">System / Vault 01</p>
      </section>
      <section className="flex items-center justify-center px-6 py-12 sm:px-10 lg:px-10">
        <div className="w-full max-w-md">
          <p className="technical-label mb-4">01 / Sign in</p>
          <h2 className="text-2xl font-medium">Administrator login</h2>
          <p className="mt-3 text-sm leading-6 text-muted">Use an administrator account created in Firebase Authentication.</p>
          <form onSubmit={signIn} className="mt-8 space-y-5">
            <div>
              <label htmlFor="email" className="technical-label mb-2 block">Email address</label>
              <input id="email" name="email" type="email" autoComplete="username" required value={email}
                onChange={(event) => setEmail(event.target.value)} className="field" placeholder="admin@example.com" />
            </div>
            <div>
              <label htmlFor="password" className="technical-label mb-2 block">Password</label>
              <div className="relative"><input id="password" name="password" type={showPassword ? "text" : "password"} autoComplete="current-password" required value={password}
                onChange={(event) => setPassword(event.target.value)} className="field pr-12" placeholder="Enter password" />
                <button type="button" onClick={() => setShowPassword((shown) => !shown)} aria-label={showPassword ? "Hide password" : "Show password"} aria-pressed={showPassword} className="absolute inset-y-0 right-0 flex w-11 items-center justify-center text-muted hover:text-foreground">{showPassword ? <EyeOff size={18} aria-hidden="true" /> : <Eye size={18} aria-hidden="true" />}</button></div>
            </div>
            {error && <p role="alert" className="border-l-2 border-danger pl-3 text-sm text-danger">{error}</p>}
            <Button type="submit" disabled={loading} className="h-12 w-full text-xs">{loading ? "Signing in..." : "Sign in to dashboard"}</Button>
          </form>
          <p className="mt-7 border-t hairline pt-5 text-xs leading-6 text-muted">Only accounts listed as administrators can open the console.</p>
        </div>
      </section>
    </main>
  );
}
