"""Server time: GET /api/v1/time (TimeController)."""
from dsl import *


model("ServerTime", "The server clock at the moment it answered.", [
    field("serverTime", INT64, "Server time as Unix milliseconds."),
    field("serverTimeIso", TIME, "The same instant as a UTC timestamp."),
    field("clientTime", INT64, "The clientTime query value, echoed.", opt=True),
    field("skew", INT64, "serverTime minus clientTime, in milliseconds, when clientTime was sent.", opt=True),
])

op("time.get", "GET", "time", client="Time", fn="GetServerTime", cred="none",
   doc="Reads the server's clock. Anonymous.",
   params=[q("clientTime", INT64, "The caller's clock as Unix milliseconds; the answer then includes the skew.")],
   returns="ServerTime")
