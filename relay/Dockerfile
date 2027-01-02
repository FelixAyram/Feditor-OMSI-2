FROM node:22-alpine
COPY feditor-relay.mjs /
USER node
ENV HOST=0.0.0.0 PORT=8787
EXPOSE 8787
CMD ["node", "/feditor-relay.mjs"]
