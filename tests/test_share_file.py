#!/usr/bin/env python3
"""scripts/share_file.py: only the one file under its own path, and it stops when its owner does."""
import importlib.util, pathlib, subprocess, sys, tempfile, threading, time, types, urllib.error, urllib.request

script = pathlib.Path(__file__).resolve().parent.parent / "scripts" / "share_file.py"
spec = importlib.util.spec_from_file_location("share_file", script)
share = importlib.util.module_from_spec(spec)
spec.loader.exec_module(share)

with tempfile.TemporaryDirectory() as d:
    f = pathlib.Path(d, "Photo ä \"1\".bin")
    f.write_bytes(bytes(range(256)) * 9000)
    pathlib.Path(d, "secret.txt").write_text("no")
    server, url = share.make_server("127.0.0.1", str(f))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with urllib.request.urlopen(url) as r:
        assert r.read() == f.read_bytes() and "filename*=UTF-8''Photo%20%C3%A4" in r.headers["Content-Disposition"]
    base = url.rsplit("/", 1)[0]
    assert len(url.rsplit("/", 1)[1]) >= 32
    for bad in ("/", "/secret.txt", "/../secret.txt", url[len(base):] + "/", url[len(base):] + "?x"):
        try:
            urllib.request.urlopen(base + bad)
            raise SystemExit("served " + bad)
        except urllib.error.HTTPError as e:
            assert e.code == 404
    odd, _ = share.make_server("127.0.0.1", "/x/caf\udce9")  # (a name that is not UTF-8)
    odd.server_close()
    f.unlink()
    try:
        urllib.request.urlopen(url)
        raise SystemExit("served a file that is gone")
    except urllib.error.HTTPError as e:
        assert e.code == 404
    server.shutdown()

    # A VPN and a bridge have no device; the card with the default route wins.
    net = pathlib.Path(d, "net")
    for i, real in (("tun0", 0), ("docker0", 0), ("eth0", 1), ("wlan0", 1)):
        (net / i / "device" if real else net / i).mkdir(parents=True)
    addr = '[%s]' % ",".join('{"ifname":"%s","addr_info":[{"local":"%s"}]}' % x for x in (("tun0", "10.0.0.1"), ("docker0", "172.17.0.1"), ("eth0", "192.168.1.2"), ("wlan0", "192.168.1.3")))
    run = lambda a, **k: types.SimpleNamespace(stdout='[{"dev":"tun0"},{"dev":"wlan0"}]' if "route" in a else addr)
    assert share.lan_address(run, net) == "192.168.1.3"
    assert share.lan_address(lambda a, **k: types.SimpleNamespace(stdout=""), net) is None

    f.write_text("x")
    p = subprocess.Popen([sys.executable, "-I", str(script), str(f)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    p.stdout.readline()  # (empty without a network)
    p.stdin.close()
    p.wait(5)
print("ok")
