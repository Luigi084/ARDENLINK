import asyncio, json, httpx, websockets, time
async def main():
    t=httpx.post("http://127.0.0.1:8099/api/v1/login",json={"email":"l@t.fr","password":"motdepasse123"}).json()["token"]
    async with websockets.connect("ws://127.0.0.1:8099/api/v1/ws") as ws:
        await ws.send(json.dumps({"type":"auth","token":t})); h=json.loads(await ws.recv())
        dev=h["devices"][0]["id"]
        await ws.send(json.dumps({"type":"connect","device_id":dev,"ref":1}))
        pend=None
        while True:
            m=json.loads(await ws.recv())
            if m["type"]=="connect_pending": pend=m
            if m["type"]=="signal": print("offre:", {k:m["payload"][k] for k in ("kind","streaming_configured")}); break
        t0=time.time()
        await ws.send(json.dumps({"type":"signal","to":pend["to"],"session":pend["session"],"payload":{"kind":"pair_request","pin":"4821","client_name":"PC-WINDOWS"}}))
        while True:
            m=json.loads(await asyncio.wait_for(ws.recv(),60))
            if m["type"]=="signal": print("resultat (%.1fs):"%(time.time()-t0), m["payload"]); break
asyncio.run(main())
