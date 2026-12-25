FROM ubuntu:20.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    gunicorn python3-flask sqlite3 \
    && install -d -m 0777 /media/catalog
WORKDIR /srv
COPY catalog.py service.py ./
EXPOSE 8090
CMD ["gunicorn","--bind","0.0.0.0:8090","--workers","1","--threads","2","service:app"]
