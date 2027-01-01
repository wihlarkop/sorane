# Multi-stage Dockerfile for Sorane Site Hub (Astro + Starlight -> nginx:alpine)
# For low-RAM VPS deployments where `npm run build` cannot run on the host,
# build `dist/` in CI or locally and see sorane/site/README.md for pre-built mode.

FROM node:22-alpine AS builder
WORKDIR /app

COPY package.json package-lock.json* ./
RUN if [ -f package-lock.json ]; then \
      npm ci --no-audit --no-fund; \
    else \
      npm install --no-audit --no-fund; \
    fi

COPY . .
RUN npm run build

FROM nginx:alpine AS runtime
COPY nginx.conf /etc/nginx/nginx.conf
COPY --from=builder /app/dist /usr/share/nginx/html

EXPOSE 80
CMD ["nginx", "-g", "daemon off;"]
