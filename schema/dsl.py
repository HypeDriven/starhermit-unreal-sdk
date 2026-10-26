"""The schema language the SDK's models and operations are written in.

Each schema/<area>.py module describes one area of the API with the functions below; running
tools/generate_sdk.py turns every module into USTRUCT models with hand-written-style JSON codecs and
typed service clients under Plugins/Starhermit/Source/Starhermit/{Public,Private}/Generated.

Why generate: the API has ~300 operations and the contract for each one is a route, a verb, a
query, a body and a response shape. Writing those 300 times by hand is where copy-paste bugs come
from; describing them once and generating the C++ keeps every operation going through exactly the
same request/response path. Anything that is more than a route (sign-in flows, uploads, socket
protocols) is hand-written C++ next to the generated code.

Types
-----
STR, GUID (canonical string), INT (int32), INT64, DOUBLE, FLOAT, BOOL, TIME (FDateTime, UTC),
JSON (FStarhermitJsonValue, a document whose shape the game or the server owns),
a model name ("GameInfo" -> FStarhermitGameInfo), LIST(t), MAP(t) (string keys), PAGE("Model").

Optional fields (opt=True) on a read-only model: strings, GUIDs, lists and maps stay plain (empty
when absent), TIME stays FDateTime (zero ticks when absent), and numbers, booleans and nested models
become TOptional<T>. On a model that is ever written (write=True) every optional field is a
TOptional<T> and is omitted from the JSON when unset; clearable=True adds a bClear<Name> flag that
writes an explicit null (PATCH semantics).
"""

from dataclasses import dataclass, field as dc_field
from typing import List, Optional, Union

# ---------------------------------------------------------------------------------------------
# Types
# ---------------------------------------------------------------------------------------------


@dataclass(frozen=True)
class Prim:
    name: str


STR = Prim("STR")
GUID = Prim("GUID")
INT = Prim("INT")
INT64 = Prim("INT64")
DOUBLE = Prim("DOUBLE")
FLOAT = Prim("FLOAT")
BOOL = Prim("BOOL")
TIME = Prim("TIME")
JSON = Prim("JSON")


@dataclass(frozen=True)
class ListOf:
    item: object


@dataclass(frozen=True)
class MapOf:
    value: object


@dataclass(frozen=True)
class PageOf:
    item: str


def LIST(item):
    return ListOf(item)


def MAP(value):
    return MapOf(value)


def PAGE(item: str):
    return PageOf(item)


# Response kinds that are not models.
@dataclass(frozen=True)
class Special:
    name: str


NOCONTENT = Special("NOCONTENT")
BYTES = Special("BYTES")

# ---------------------------------------------------------------------------------------------
# Declarations
# ---------------------------------------------------------------------------------------------


@dataclass
class Field:
    wire: str
    type: object
    doc: str = ""
    opt: bool = False
    name: Optional[str] = None
    clearable: bool = False
    aliases: List[str] = dc_field(default_factory=list)


@dataclass
class Model:
    name: str
    doc: str
    fields: List[Field]
    write: bool = False
    read: bool = True
    module: str = ""


@dataclass
class Param:
    wire: str
    type: object
    doc: str = ""
    opt: bool = True
    name: Optional[str] = None
    kind: str = "query"  # or "header"
    repeat: bool = False  # a list sent as name=a&name=b


@dataclass
class Client:
    name: str
    doc: str
    scope: List[tuple] = dc_field(default_factory=list)  # [(placeholder, CppName, doc)]
    credential_member: bool = False
    extends: bool = False
    accessor: Optional[str] = None
    module: str = ""


@dataclass
class Op:
    id: str
    method: str
    path: str
    client: str
    fn: str
    doc: str
    returns: object = NOCONTENT
    unwrap: Optional[str] = None
    params: List[Param] = dc_field(default_factory=list)
    body: object = None
    body_doc: str = ""
    cred: str = "account"
    idempotent: Optional[bool] = None
    path_docs: dict = dc_field(default_factory=dict)
    accepts_not_modified: bool = False
    module: str = ""


class Registry:
    def __init__(self):
        self.models = {}
        self.clients = {}
        self.ops = []
        self.current_module = ""


REGISTRY = Registry()


def field(wire, type, doc="", *, opt=False, name=None, clearable=False, aliases=None):
    return Field(wire, type, doc, opt, name, clearable, list(aliases or []))


def model(name, doc, fields, *, write=False, read=True):
    if name in REGISTRY.models:
        raise ValueError(f"model {name} declared twice ({REGISTRY.models[name].module} and {REGISTRY.current_module})")
    REGISTRY.models[name] = Model(name, doc, list(fields), write, read, REGISTRY.current_module)
    return name


def request(name, doc, fields):
    """A model only ever sent: written, never read."""
    return model(name, doc, fields, write=True, read=False)


def q(wire, type=None, doc="", *, opt=True, name=None, repeat=False):
    return Param(wire, type or STR, doc, opt, name, "query", repeat)


def header(wire, doc="", *, name=None):
    return Param(wire, STR, doc, True, name, "header")


def client(name, doc, *, scope=None, credential_member=False, extends=False, accessor=None):
    if name in REGISTRY.clients:
        raise ValueError(f"client {name} declared twice")
    REGISTRY.clients[name] = Client(name, doc, list(scope or []), credential_member, extends, accessor, REGISTRY.current_module)
    return name


def op(id, method, path, *, client, fn, doc, returns=NOCONTENT, unwrap=None, params=None, body=None,
       body_doc="", cred="account", idempotent=None, path_docs=None, accepts_not_modified=False):
    REGISTRY.ops.append(Op(id, method.upper(), path, client, fn, doc, returns, unwrap, list(params or []), body,
                           body_doc, cred, idempotent, dict(path_docs or {}), accepts_not_modified,
                           REGISTRY.current_module))
