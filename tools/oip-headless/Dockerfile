# 画面なしのOIP。ビルド元（context）は、このリポジトリの一番上。
FROM node:24-slim
WORKDIR /app/parts/oip
COPY parts/oip/package.json parts/oip/package-lock.json ./
RUN npm ci --ignore-scripts --no-audit --no-fund && npm cache clean --force
COPY parts/oip ./
COPY tools/oip-headless /app/tools/oip-headless
USER node
WORKDIR /app
CMD ["node", "tools/oip-headless/server.mjs"]
