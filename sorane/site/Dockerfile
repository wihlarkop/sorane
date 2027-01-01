# Multi-stage Dockerfile for Sorane Site Hub (Astro + Starlight with Bun -> nginx:alpine)

FROM oven/bun:1-alpine AS builder
WORKDIR /app

COPY package.json bun.lock* bun.lockb* ./
RUN if [ -f bun.lock ] || [ -f bun.lockb ]; then \
      bun install --frozen-lockfile; \
    else \
      bun install; \
    fi

COPY . .
RUN bun run build

FROM nginx:alpine-slim AS runtime
COPY nginx.conf /etc/nginx/nginx.conf
RUN rm -rf /usr/share/nginx/html/*
COPY --from=builder /app/dist /usr/share/nginx/html

EXPOSE 80
CMD ["nginx", "-g", "daemon off;"]
