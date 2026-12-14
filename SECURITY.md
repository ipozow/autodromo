# Security policy

This project is a technology preview. Security fixes target the current `main` branch. There are no maintained older release branches.

## Report privately

Use [Report a vulnerability](https://github.com/ipozow/autodromo/security/advisories/new) to contact the maintainer privately. If the form is unavailable, open a public issue asking for a private contact channel and omit all sensitive details. Keep the technical report private until disclosure is coordinated.

Include the affected commit, macOS and Xcode versions, hardware family, the smallest reproducible case, expected behavior, observed impact and any suggested fix. Remove personal paths, signing identities, credentials and unrelated logs. Attach only files you have permission to share.

Relevant inputs include local ghost records, meshes, terrain, images, measurement imports and release tooling. Use disposable data for tests. Only run scripts and build workflows from a revision you trust. Do not submit other people's recordings or unredacted system traces.

## Local data and distribution

The game stores local driver names, lap times, dates, splits and personal best recordings under `~/Library/Application Support/Autodromo/Records/` on macOS or in Application Support inside the iPhone app container. Anyone with access to the app can switch profiles. Exclude the database, its journal files and legacy recordings from reports. Screenshots can show a driver name. Benchmark CSVs and captures remain at the selected local path. Optional geospatial reconstruction can download public data. The game itself works offline.

Build from reviewed source. Local packages use ad hoc signing and carry no Developer ID notarization. SHA-256 sums check download integrity. They do not authenticate a publisher independently of GitHub.
