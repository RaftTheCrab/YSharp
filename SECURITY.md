# Security Policy

## Supported versions
Y# is currently in early bootstrap stage (`ysc` in `compiler/bootstrap/`). Only the latest commit on `main` is maintained.

## Reporting a vulnerability
If you discover a **security vulnerability** or a **compiler safety soundness bug** (for example, safe Y# code bypassing `S1`–`S12` to cause memory corruption or undefined behavior without `unsafe`):

1. **Do not** open a public issue with exploit details.
2. Use GitHub's **Private Vulnerability Reporting** ("Report a vulnerability" in the **Security** tab of this repository) to send:
   - A minimal `.ys` reproduction case
   - The expected error or trap vs. actual behavior
   - Your OS and the commit hash (or `ysc` build) used to reproduce it

We will acknowledge reports as soon as possible and coordinate a fix before public disclosure.
