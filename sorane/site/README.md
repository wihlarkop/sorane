# Sorane Site Hub (`sorane/site/`)

Unified static website, Starlight documentation, showcase gallery, and WebAssembly demo hub for **Sorane** firmware and **Sorane Studio** (`1.2.0`), ready for **Dokploy (`nginx:alpine`)** at `https://sorane.wihlarkop.com` or **GitHub Pages**.

## Local Development & Build

```sh
cd sorane/site
npm install
npm run dev      # local preview at http://localhost:4321
npm run build    # outputs static site to sorane/site/dist/
```

## Documentation Structure

The Starlight docs are organized into two top-level sections:

1. **Sorane (Firmware)** — Overview & Highlights, Features, Install & Migrate, Updates & Recovery, Changelog / Release Notes, Audio/EQ/DAC, Themes & Screensavers, Web Remote & Lyric Studio, Interactive Web Demo, Showcase Guide, and FAQ & Licenses.
2. **Sorane Studio (Desktop App)** — Overview & Download (`1.2.0`), Flash/Update/Backup, and Studio Tools & Settings.

## Integrating the Interactive Web Demo (`/demo/`)

Build the Emscripten WebAssembly demo into `sorane/site/public/demo/` before running `npm run build`:

```sh
sh sorane/webdemo/build.sh --out sorane/site/public/demo
```

If `public/demo/discui.wasm` has not been built yet, `/demo/` displays a clean fallback banner with build instructions.

## Deploying to Dokploy (`nginx:alpine`)

1. Point Dokploy at `sorane/site/` with `Dockerfile` (multi-stage Node 22 build -> `nginx:alpine` on port 80).
2. Configure domain `sorane.wihlarkop.com` with HTTPS termination in Dokploy/Traefik.
3. **Low-RAM VPS option:** If your VPS lacks RAM for `npm run build`, build `sorane/site/dist/` in CI or locally and serve `dist/` + `sorane/site/nginx.conf` directly in an `nginx:alpine` container:
   ```dockerfile
   FROM nginx:alpine
   COPY nginx.conf /etc/nginx/nginx.conf
   COPY dist /usr/share/nginx/html
   EXPOSE 80
   ```

`nginx.conf` explicitly serves `.wasm` as `application/wasm`, enables gzip, configures `'wasm-unsafe-eval'` only on `/demo/`, and omits COOP/COEP headers (not needed by single-threaded Emscripten).

## CI Verification

`.github/workflows/site.yml` build-verifies the Astro + Starlight site on pushes/PRs to `main` touching `sorane/site/**`, `CHANGELOG.md`, or `.github/workflows/site.yml`, and can also be run manually via `workflow_dispatch`.
