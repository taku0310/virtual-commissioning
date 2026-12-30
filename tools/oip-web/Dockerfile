# OIPのブラウザ版と、通信の中継。ビルド元（context）は、このリポジトリの一番上。
FROM node:24-slim AS build
WORKDIR /oip
COPY parts/oip/package.json parts/oip/package-lock.json ./
RUN npm ci --ignore-scripts --no-audit --no-fund
COPY parts/oip ./
# OIPの npm run build から、型の検査など、できるものを変えない手順を除いたもの
RUN npx vite build && node scripts/optimize-assets.mjs

FROM node:24-slim
WORKDIR /app/tools/oip-web
COPY tools/oip-web/package.json tools/oip-web/package-lock.json ./
RUN npm ci --no-audit --no-fund && npm cache clean --force
COPY parts/oip/scripts/lib/pagesHost.cjs /app/parts/oip/scripts/lib/pagesHost.cjs
COPY tools/oip-web ./
COPY --from=build /oip/dist /dist
USER node
EXPOSE 8081
CMD ["node", "server.mjs"]
