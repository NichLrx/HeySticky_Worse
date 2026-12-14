# Security Policy

## Supported versions

Only the [latest release](https://github.com/TaDuy2005/heysticky/releases/latest) gets security fixes. Software
Update on the Sticky installs it; a Sticky that had HeySticky older than v1.3.1 installed before 27 November 2026
needs one update over USB first (see the [README](README.md)).

## Reporting a vulnerability

**Please don't open a public issue for a security problem.** Report it privately instead:

- On GitHub: **Security → [Report a vulnerability](https://github.com/TaDuy2005/heysticky/security/advisories/new)**, or
- By email: [heystickyreport@gmail.com](mailto:heystickyreport@gmail.com), with "Security" in the subject.

Please include:

- The HeySticky version (**Settings → About** on the Sticky).
- What an attacker could do, and what they need first (being on the same Wi-Fi, joining the Sticky's hotspot, and so on).
- The steps to reproduce it, or a proof of concept.

HeySticky is maintained by one person. You'll get a reply within 7 days, and a fix will follow as soon as possible
after that. Once a fix is released you'll be credited in its release notes, unless you'd rather not be.

## Scope

In scope:

- The HeySticky firmware, including the secrets it keeps: Wi-Fi passwords, AI API keys and the Bambu Lab access code.
- The setup page the Sticky serves over its hotspot or the home Wi-Fi, and its API.
- HeySticky Helper on the Mac, which listens on port 8767, and its pairing with the Sticky.
- Software Update and the files attached to GitHub Releases.

Out of scope:

- The services HeySticky connects to: AI providers, Open-Meteo, Bambu Lab, GitHub.
- The reTerminal Sticky hardware and its bootloader, and Sticky Playground, which are Seeed Studio's.
- Attacks that need the Sticky in hand, or an account on the Mac running the Helper: neither is protected against
  its owner's own access.
