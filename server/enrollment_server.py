from datetime import datetime
from uuid import uuid4
from fastapi import FastAPI
from pydantic import BaseModel

app = FastAPI(title="IoT Enrollment Server - Lab 1")
devices = {}

class Enrollment(BaseModel):
    mac_address: str
    student_id: str
    firmware_version: str
    rssi_dbm: int

@app.post("/api/v1/enroll", status_code=201)
def enroll(req: Enrollment):
    mac = req.mac_address.replace(":", "").upper()
    token = uuid4().hex[:16]
    devices[mac] = {**req.model_dump(), "device_token": token,
                    "enrolled_at": datetime.now().isoformat(timespec="seconds")}
    return {"status": "enrolled",
            "device_token": token,
            "assigned_mqtt_topic": f"lab/devices/{mac}/telemetry",
            "telemetry_interval_sec": 10}

@app.get("/api/v1/devices")
def list_devices():
    return {"count": len(devices), "devices": list(devices.values())}