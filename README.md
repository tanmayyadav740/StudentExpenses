# StudentSpend — Student Expense Tracker

A responsive student expense tracker with a C++17 HTTP backend, HTML/CSS/JavaScript frontend, and SQLite persistence. Each account has its own budget and expenses.

## Features

- Email/password registration and login
- Per-user expenses and monthly budget
- Add, list, search, filter, and delete expenses
- Category totals, budget progress, and savings suggestion
- Responsive layout for desktop and mobile browsers
- Installable Android home-screen app (Progressive Web App / PWA)
- Passwords hashed with PBKDF2-HMAC-SHA256; random session tokens stored as SHA-256 hashes
- SQLite database with foreign-key isolation between users

## Project layout

```text
StudentSpend/
├── backend/main.cpp
├── frontend/index.html
├── frontend/style.css
├── frontend/app.js
├── Dockerfile
└── README.md
```

## Run locally (Windows)

### 1. Install prerequisites

Install:
- MSYS2 MinGW-w64 UCRT64 toolchain (g++, make)
- CMake is optional
- Git (optional)

This backend also needs the development headers/libraries for:
- cpp-httplib
- nlohmann-json
- SQLite3
- OpenSSL

The easiest reproducible route is Docker Desktop (recommended), because the Dockerfile installs all C++ dependencies.

### 2. Run with Docker

Install Docker Desktop, open a terminal in the project folder, then:

```bash
docker build -t studentspend .
docker run --rm -p 8080:8080 -v studentspend-data:/var/data studentspend
```

Open http://localhost:8080

The named Docker volume keeps your local database between container restarts.

### 3. Test the app

- Register a new account.
- Set a monthly budget.
- Add Food, Travel, Shopping, Education, or Other expenses.
- Visit Transactions and Spending insights.
- Create a second account in a private/incognito browser window to verify that users see separate data.

## Deploy on Render

1. Push this folder to a GitHub repository.
2. In Render, choose **New → Web Service** and connect the repository.
3. Select **Docker** as the runtime/environment.
4. Set the Dockerfile path to `./Dockerfile`.
5. Set the health check path to `/api/health`.
6. Deploy.

### Important: persistent database storage

The app uses SQLite at `DB_PATH`, defaulting to `/var/data/studentspend.db` in the Docker image. On Render, attach a persistent disk mounted at `/var/data`. Without persistent storage, SQLite data may be lost when the service is redeployed or its instance is replaced. Persistent disks may require a paid Render plan; check current Render pricing and disk availability before relying on this for real users.

For multiple service instances or a production application with significant usage, use a managed PostgreSQL database instead of SQLite and adapt the database layer. A single SQLite file should be used by one running service instance with a persistent disk.

## API endpoints

All private endpoints require the HttpOnly session cookie created by login/register.

| Method | Endpoint | Purpose |
|---|---|---|
| GET | `/api/health` | Health check |
| POST | `/api/register` | Create account |
| POST | `/api/login` | Sign in |
| POST | `/api/logout` | Sign out |
| GET | `/api/me` | Current user |
| GET | `/api/dashboard` | Budget totals and category totals |
| GET | `/api/expenses` | Current user's expenses |
| POST | `/api/expenses` | Add an expense |
| DELETE | `/api/expenses/:id` | Delete own expense |
| PUT | `/api/budget` | Set monthly budget |

## Security and scope notes

- Passwords are not stored in plain text.
- Session cookies are HttpOnly and SameSite=Lax; the Secure flag is enabled when the `RENDER=true` environment variable is present.
- Use HTTPS in production. Do not disable the platform's TLS.
- This is a college-project starter, not a fully audited financial service. Add rate limiting, email verification, password reset, backups, monitoring, CSRF protection appropriate to your deployment, and stronger operational controls before public production use.
- The budget belongs to each account. Dashboard totals and category summaries are calculated for the current calendar month; the Transactions page retains the full expense history.

## Install on Android

After deploying over HTTPS, open the website in Chrome on Android, open the browser menu, and choose **Install app** or **Add to Home screen** (wording varies). The PWA uses the same website and C++ backend; it is not a separately compiled native APK. Sign in while online to use account features. API data is not cached for offline use.
