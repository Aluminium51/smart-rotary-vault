# Smart Rotary Vault — Web Dashboard

Next.js (App Router) dashboard for the Smart Rotary & Tamper Vault, backed by Firebase Authentication and Realtime Database.

**Full setup (Firebase project, environment variables, ESP32, start-up order): see [`../Version_2/README.md`](../Version_2/README.md).**

## Quick start

```bash
cp .env.example .env.local   # then fill in the Firebase values
pnpm install
pnpm dev                     # http://localhost:3000
```

## Commands

```bash
pnpm dev                 # development server
pnpm lint                # ESLint
pnpm exec tsc --noEmit   # type-check
pnpm test                # unit tests (data validation)
pnpm build               # production build
```

## Structure

| Path | Role |
|---|---|
| `src/app/(console)/` | Auth-gated pages: dashboard, logs, settings |
| `src/app/api/commands/route.ts` | Server-only creation of remote commands (verifies admin, Admin SDK) |
| `src/hooks/use-auth.tsx`, `use-vault-data.tsx` | Login state, admin check, realtime listeners |
| `src/services/vault-service.ts` | Database subscriptions and command requests |
| `src/lib/vault-parse.ts` | Validation of untrusted device data |
| `src/lib/firebase.ts` / `firebase-admin.ts` | Client SDK / server-only Admin SDK |

Design rules: [`DESIGN.md`](DESIGN.md). Architecture: [`../docs/ARCHITECTURE.md`](../docs/ARCHITECTURE.md).
