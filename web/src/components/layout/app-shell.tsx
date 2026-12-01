"use client";

import { useEffect } from "react";
import Link from "next/link";
import { usePathname, useRouter } from "next/navigation";
import { Activity, FileClock, LockKeyhole, LogOut, Settings2 } from "lucide-react";
import { AuthProvider, useAuth } from "@/hooks/use-auth";
import { useVaultData, VaultDataProvider } from "@/hooks/use-vault-data";
import { isOnline } from "@/lib/vault-parse";

const links = [
  { href: "/dashboard", label: "Control center", shortLabel: "Control", icon: Activity },
  { href: "/logs", label: "Event history", shortLabel: "Events", icon: FileClock },
  { href: "/settings", label: "Device info", shortLabel: "Device", icon: Settings2 },
];

function GateMessage({ title, detail, action }: { title: string; detail: string; action?: React.ReactNode }) {
  return (
    <main className="flex min-h-dvh items-center justify-center p-6">
      <div role="status" className="panel w-full max-w-md p-6">
        <p className="technical-label">SRV / CONTROL</p>
        <h1 className="mt-4 text-xl font-medium uppercase">{title}</h1>
        <p className="mt-3 text-sm leading-6 text-muted">{detail}</p>
        {action && <div className="mt-6">{action}</div>}
      </div>
    </main>
  );
}

function LinkIndicator() {
  const { status, now, loading } = useVaultData();
  const online = isOnline(status, now);
  const label = loading ? "Connecting to cloud" : online ? "Live / device online" : "Device offline / data may be stale";
  return (
    <div className="flex items-start gap-3 text-[.68rem] leading-5 tracking-[.12em] uppercase text-muted">
      <span className={`mt-[.45rem] size-1.5 shrink-0 ${online ? "bg-success" : "bg-offline"}`} aria-hidden="true" /><span>{label}</span>
    </div>
  );
}

function Console({ children, email }: Readonly<{ children: React.ReactNode; email: string }>) {
  const pathname = usePathname();
  const { signOut } = useAuth();
  return (
    <div className="min-h-dvh">
      <a href="#main-content" className="sr-only focus:not-sr-only focus:absolute focus:z-50 focus:bg-foreground focus:p-3 focus:text-background">Skip to content</a>
      <header className="border-b hairline">
        <div className="mx-auto flex max-w-[1440px] flex-wrap items-center justify-between gap-4 px-4 py-4 md:px-8">
          <Link href="/dashboard" className="flex items-center gap-3 text-sm font-medium tracking-[.1em] uppercase">
            <span className="flex size-9 items-center justify-center border border-white/40"><LockKeyhole size={18} aria-hidden="true" /></span>
            <span>SRV<span className="text-muted"> / </span>CONTROL</span>
          </Link>
          <div className="flex flex-wrap items-center gap-x-6 gap-y-2">
            <LinkIndicator />
            <button type="button" onClick={() => void signOut()} className="flex items-center gap-2 border border-white/25 px-3 py-2 text-[.68rem] uppercase hover:bg-elevated" aria-label={`Sign out ${email}`}>
              <LogOut size={14} aria-hidden="true" /> Sign out
            </button>
          </div>
        </div>
      </header>
      <div className="mx-auto grid max-w-[1440px] grid-cols-[minmax(0,1fr)] md:grid-cols-[216px_minmax(0,1fr)]">
        <nav aria-label="Primary navigation" className="border-b hairline md:min-h-[calc(100dvh-73px)] md:border-r md:border-b-0">
          <div className="grid grid-cols-3 md:flex md:flex-col md:py-7">
            {links.map(({ href, label, shortLabel, icon: Icon }, index) => (
              <Link key={href} href={href} aria-current={pathname === href ? "page" : undefined}
                aria-label={label}
                className={`flex min-w-0 items-center justify-center gap-2 border-b-2 px-2 py-4 text-[.65rem] uppercase tracking-[.08em] transition-colors hover:bg-elevated md:justify-start md:gap-3 md:border-b-0 md:border-l-2 md:px-5 md:text-xs ${pathname === href ? "border-white bg-surface text-white" : "border-transparent text-muted"}`}>
                <span className="hidden text-[.65rem] text-muted md:inline">0{index + 1}</span><Icon size={16} aria-hidden="true" /><span className="md:hidden">{shortLabel}</span><span className="hidden md:inline">{label}</span>
              </Link>
            ))}
          </div>
          <div className="hidden border-t hairline px-6 py-5 text-[.68rem] leading-5 break-all text-muted md:block">VAULT / 01<br />FIREBASE LIVE<br />{email}</div>
        </nav>
        <main id="main-content" className="min-w-0 px-4 py-7 md:px-8 md:py-9 lg:px-10">{children}</main>
      </div>
    </div>
  );
}

function Gate({ children }: Readonly<{ children: React.ReactNode }>) {
  const { auth, signOut } = useAuth();
  const router = useRouter();

  useEffect(() => {
    if (auth.status === "signed-out") router.replace("/login");
  }, [auth.status, router]);

  switch (auth.status) {
    case "admin":
      return <VaultDataProvider><Console email={auth.user.email ?? auth.user.uid}>{children}</Console></VaultDataProvider>;
    case "not-admin":
      return <GateMessage title="Access denied" detail={`${auth.user.email ?? "This account"} is not listed as a vault administrator. Ask the project owner to add your UID under /admins in Firebase.`}
        action={<button type="button" onClick={() => void signOut()} className="border border-white/25 px-4 py-2 text-xs uppercase hover:bg-elevated">Sign out</button>} />;
    case "not-configured":
      return <GateMessage title="Firebase not configured" detail="Copy web/.env.example to web/.env.local, fill in the Firebase values, then restart pnpm dev." />;
    case "error":
      return <GateMessage title="Authentication error" detail={auth.message} />;
    default:
      return <GateMessage title="Verifying session" detail="Checking administrator access…" />;
  }
}

export function AppShell({ children }: Readonly<{ children: React.ReactNode }>) {
  return <AuthProvider><Gate>{children}</Gate></AuthProvider>;
}
