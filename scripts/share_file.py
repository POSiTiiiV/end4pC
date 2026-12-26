#!/usr/bin/env python3
"""share_file.py FILE: one file for a phone on the same network (the shelf of the dashboard shows the address as a QR code).

Prints the address and serves that one file under a random path, on the address of the network card only, until stdin closes (the card was closed,
or the shell ended) or 10 minutes have passed. Nothing else is served and no folder is ever listed."""
import hmac, http.server, json, os, pathlib, secrets, shutil, subprocess, sys, threading, urllib.parse

MINUTES = 10


def lan_address(run=subprocess.run, net=pathlib.Path("/sys/class/net")):
    """The address of a real network card (a VPN or a container bridge has no device), the one with the default route first."""
    def ip(*args):
        return json.loads(run(["ip", "-4", "-j", *args], capture_output=True, text=True).stdout or "[]")
    default = [r.get("dev") for r in ip("route", "show", "default")]
    found = [(i["ifname"] not in default, a["local"]) for i in ip("addr", "show", "up", "scope", "global")
             if (net / i["ifname"] / "device").exists() for a in i["addr_info"]]
    return min(found)[1] if found else None


def make_server(address, file):
    path = "/" + secrets.token_urlsafe(24)
    name = urllib.parse.quote(os.fsencode(os.path.basename(file)), safe="")

    class Handler(http.server.BaseHTTPRequestHandler):
        timeout = 60
        server_version, sys_version = "end4pC", ""

        def do_GET(self):
            if not hmac.compare_digest(self.path.encode("utf-8", "replace"), path.encode()):
                return self.send_error(404)
            try:
                f = open(file, "rb")
            except OSError:
                return self.send_error(404)
            with f:
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(os.fstat(f.fileno()).st_size))
                self.send_header("Content-Disposition", "attachment; filename*=UTF-8''" + name)
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                if self.command == "GET":
                    try:
                        shutil.copyfileobj(f, self.wfile, 1 << 20)
                    except OSError:
                        self.close_connection = True

        do_HEAD = do_GET

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer((address, 0), Handler)
    return server, "http://%s:%d%s" % (address, server.server_address[1], path)


if __name__ == "__main__":
    file = os.path.realpath(sys.argv[1])
    address = lan_address()
    if not address or not os.path.isfile(file):
        sys.exit("no network" if not address else "not a file")
    server, url = make_server(address, file)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(url, flush=True)
    end = threading.Timer(MINUTES * 60, os._exit, [0])
    end.daemon = True
    end.start()
    sys.stdin.read()
    os._exit(0)
