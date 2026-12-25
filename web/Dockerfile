FROM nginx:1.18.0-alpine
RUN mkdir -p /usr/share/nginx/html/catalog
COPY site.conf /etc/nginx/conf.d/default.conf
COPY public/ /usr/share/nginx/html/
EXPOSE 8080
