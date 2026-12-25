const $ = id => document.getElementById(id);
const origin = "http://127.0.0.1:8784", issuer = origin + "/oidc";
const client = "camera-web", redirect = origin + "/callback";
const DEVICE_TOKEN_KEY = "studio_device_token";
const b64 = bytes => btoa(String.fromCharCode(...new Uint8Array(bytes)))
  .replaceAll("+", "-").replaceAll("/", "_").replaceAll("=", "");
const decode = s => Uint8Array.from(atob(s.replaceAll("-", "+").replaceAll("_", "/")), c => c.charCodeAt(0));
const text = new TextEncoder();
const random = () => b64(crypto.getRandomValues(new Uint8Array(32)));
let token;

function action(f) {
  return async event => {
    event?.preventDefault();
    try { $("message").textContent = ""; await f(); }
    catch (e) { $("message").textContent = e.message; }
  };
}
async function checked(url, options) {
  const res = await fetch(url, options);
  if (!res.ok) throw new Error(`Request failed (${res.status})`);
  return res;
}
async function verifyIdToken(idToken, expectedNonce) {
  const parts = idToken.split(".");
  if (parts.length !== 3) throw new Error("Invalid ID token");
  const object = s => JSON.parse(new TextDecoder().decode(decode(s)));
  const header = object(parts[0]);
  const jwks = await (await checked(issuer + "/keys")).json();
  const jwk = jwks.keys.find(k => k.kid === header.kid && k.alg === "RS256" && k.use === "sig");
  if (!jwk || header.alg !== "RS256") throw new Error("Unknown identity key");
  const key = await crypto.subtle.importKey("jwk", jwk, {name:"RSASSA-PKCS1-v1_5", hash:"SHA-256"}, false, ["verify"]);
  const valid = await crypto.subtle.verify("RSASSA-PKCS1-v1_5", key, decode(parts[2]), text.encode(parts.slice(0,2).join(".")));
  const id = object(parts[1]), now = Date.now()/1000;
  if (!valid || id.iss !== issuer || id.aud !== client ||
      (expectedNonce !== undefined && id.nonce !== expectedNonce) ||
      !Number.isInteger(id.exp) || id.exp <= now || !Number.isInteger(id.iat) || id.iat > now + 30 ||
      !["alice","bob"].includes(id.sub)) throw new Error("Invalid sign-in claims");
  return id;
}
async function loadMotd() {
  try {
    const res = await fetch("/api/motd");
    if (res.status !== 200) return;
    const motd = await res.json();
    if (!motd || (motd.title === undefined && motd.body_html === undefined)) return;
    $("motd-title").textContent = motd.title ?? "";
    $("motd-body").innerHTML = motd.body_html ?? "";
    $("motd-panel").hidden = false;
  } catch {
    // MOTD feed is optional when unavailable.
  }
}
async function loadProviders() {
  const data = await (await checked(issuer + "/providers")).json();
  const list = data.providers || [];
  if (!list.length) return;
  const selected = $("social-provider").value;
  $("social-provider").replaceChildren();
  for (const p of list) {
    const option = document.createElement("option");
    option.value = p.id;
    option.textContent = p.name;
    $("social-provider").append(option);
  }
  if (list.some(p => p.id === selected)) $("social-provider").value = selected;
}
function renderLinks(accounts) {
  $("linked-accounts").replaceChildren();
  for (const item of accounts) {
    const row = document.createElement("li"), unlink = document.createElement("button");
    unlink.type = "button";
    unlink.textContent = "Unlink";
    unlink.onclick = action(async () => {
      const data = await (await checked(issuer + "/link?" + new URLSearchParams({provider: item.provider}), {
        method: "DELETE",
        headers: {Authorization: "Bearer " + token}
      })).json();
      renderLinks(data.linked_accounts || []);
    });
    row.append(`${item.provider}: ${item.handle} (${item.external_id}) `, unlink);
    $("linked-accounts").append(row);
  }
}
async function refreshLinks() {
  const data = await (await checked(issuer + "/link", {
    headers: {Authorization: "Bearer " + token}
  })).json();
  renderLinks(data.linked_accounts || []);
}
async function activateSession(accessToken, sub) {
  token = accessToken;
  $("account").textContent = sub;
  $("upload").hidden = false;
  $("social-panel").hidden = false;
  $("logout").hidden = false;
  $("remember-device").checked = Boolean(localStorage.getItem(DEVICE_TOKEN_KEY));
  await Promise.all([refresh(), loadProviders(), refreshLinks()]);
}
$("login").onclick = action(async () => {
  const state = random(), nonce = random(), verifier = random();
  const remember = $("remember-device").checked;
  sessionStorage.setItem("pending", JSON.stringify({state, nonce, verifier, remember}));
  const challenge = b64(await crypto.subtle.digest("SHA-256", text.encode(verifier)));
  location.assign(issuer + "/authorize?" + new URLSearchParams({
    client_id: client, redirect_uri: redirect, scope: "openid photos", response_type: "code",
    state, nonce, code_challenge_method: "S256", code_challenge: challenge
  }));
});
$("logout").onclick = action(async () => {
  const saved = localStorage.getItem(DEVICE_TOKEN_KEY);
  localStorage.removeItem(DEVICE_TOKEN_KEY);
  if (saved) {
    await checked(issuer + "/session", {
      method: "DELETE",
      headers: {"Content-Type": "application/json"},
      body: JSON.stringify({device_token: saved})
    });
  }
  token = undefined;
  $("account").textContent = "";
  $("upload").hidden = true;
  $("social-panel").hidden = true;
  $("logout").hidden = true;
  $("remember-device").checked = false;
  $("roll").replaceChildren();
  $("linked-accounts").replaceChildren();
});
$("social-form").onsubmit = action(async () => {
  const provider = $("social-provider").value;
  const external_id = $("social-external-id").value.trim();
  const handle = $("social-handle").value.trim();
  const data = await (await checked(issuer + "/link", {
    method: "POST",
    headers: {"Content-Type": "application/json", Authorization: "Bearer " + token},
    body: JSON.stringify({provider, external_id, handle, provider_token: random()})
  })).json();
  $("social-external-id").value = "";
  $("social-handle").value = "";
  renderLinks(data.linked_accounts || []);
});
async function callback() {
  const q = new URLSearchParams(location.search);
  history.replaceState(null, "", "/");
  const p = JSON.parse(sessionStorage.getItem("pending"));
  sessionStorage.removeItem("pending");
  if (!p || q.get("state") !== p.state || !q.get("code")) throw new Error("Unmatched sign-in response");
  const result = await (await checked(issuer + "/token", {method:"POST", body:new URLSearchParams({
    grant_type:"authorization_code", client_id:client, redirect_uri:redirect,
    code:q.get("code"), code_verifier:p.verifier
  })})).json();
  const id = await verifyIdToken(result.id_token, p.nonce);
  token = result.access_token;
  if (result.device_token) {
    localStorage.setItem(DEVICE_TOKEN_KEY, result.device_token);
  } else if (p.remember) {
    const sessionData = await (await checked(issuer + "/session", {
      method: "POST",
      headers: {"Content-Type": "application/json", Authorization: "Bearer " + token},
      body: JSON.stringify({device_name: "Companion Web"})
    })).json();
    if (sessionData.device_token) {
      localStorage.setItem(DEVICE_TOKEN_KEY, sessionData.device_token);
    }
  }
  await activateSession(token, id.sub);
}
async function restoreSession() {
  const saved = localStorage.getItem(DEVICE_TOKEN_KEY);
  if (!saved) return;
  try {
    const nonce = random();
    const res = await fetch(issuer + "/session", {
      method: "POST",
      headers: {"Content-Type": "application/json"},
      body: JSON.stringify({device_token: saved, nonce})
    });
    if (!res.ok) {
      localStorage.removeItem(DEVICE_TOKEN_KEY);
      return;
    }
    const result = await res.json();
    const id = await verifyIdToken(result.id_token, nonce);
    if (result.device_token) {
      localStorage.setItem(DEVICE_TOKEN_KEY, result.device_token);
    }
    await activateSession(result.access_token, id.sub);
  } catch (e) {
    localStorage.removeItem(DEVICE_TOKEN_KEY);
    $("message").textContent = e.message;
  }
}
function api(path, method = "GET", headers = {}, body) {
  return checked("/api/photos" + path, {method, headers:{...headers, Authorization:"Bearer " + token}, body});
}
async function refresh() {
  $("roll").replaceChildren();
  for (const p of await (await api("")).json()) {
    const row = document.createElement("li"), download = document.createElement("button"), del = document.createElement("button");
    row.append(p.id + (p.gps ? ` (${p.gps.join(", ")}) ` : " "), download, del);
    download.textContent = "Download";
    download.onclick = action(async () => {
      const link = document.createElement("a");
      link.href = URL.createObjectURL(await (await api(`/${p.id}/content`)).blob());
      link.download = p.id + ".jpg"; link.click(); setTimeout(() => URL.revokeObjectURL(link.href), 1000);
    });
    del.textContent = "Delete";
    del.onclick = action(async () => { await api("/" + p.id, "DELETE"); await refresh(); });
    $("roll").append(row);
  }
}
$("upload").onsubmit = action(async () => {
  const file = $("file").files[0];
  const headers = {"Content-Type":file.name.toLowerCase().endsWith(".zip") ? "application/zip" : "image/jpeg"};
  if ($("lat").value || $("lon").value) {
    headers["X-Latitude"] = $("lat").value; headers["X-Longitude"] = $("lon").value;
  }
  await api("", "POST", headers, file); await refresh();
});
async function startup() {
  if (location.pathname === "/callback") {
    await action(callback)();
  } else if (localStorage.getItem(DEVICE_TOKEN_KEY)) {
    await restoreSession();
  }
  await loadMotd();
}
startup();
