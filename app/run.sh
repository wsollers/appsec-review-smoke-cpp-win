set -eu
mkdir -p /run/tls /run/identity
if [ ! -f /run/tls/server.crt ] || [ ! -f /run/tls/server.key ]; then
  openssl req -x509 -newkey rsa:2048 -sha1 -nodes -days 365 \
    -subj "/CN=app" -keyout /run/tls/server.key -out /run/tls/server.crt >/dev/null 2>&1
  chmod 0644 /run/tls/server.key /run/tls/server.crt
fi
# The issuer keeps single-use codes in one worker. A restart invalidates all tokens.
gunicorn --bind 0.0.0.0:8091 --workers 1 --threads 1 identity:app &
issuer=$!
camera-api &
api=$!
trap 'kill "$issuer" "$api" 2>/dev/null || true' EXIT
trap 'exit 143' TERM
wait -n "$issuer" "$api"
exit 1
