"""Plucks, the platform currency (PlucksController, GamePlucksController, spec/plucks.html).

Three sides: the player's wallet and approvals (Plucks client, account session only), a game asking its
player to buy (Game client) with a dedicated server's delivery feed (GameServer client), and a game
owner's prices and sales (BrowserGames client). A game never moves Plucks: it creates an order, and only
the player confirms it. Amounts are whole Plucks."""
from dsl import *


ORDER = {"orderId": ("OrderId", "The order's id.")}
GAME = {"gameId": ("GameId", "The game's id (its uid).")}
ITEM = {**GAME, "key": ("ItemKey", "The item's key: 1 to 64 of a-z, 0-9, '.', '_' and '-'.")}

model("PluckBalance", "The caller's balance.", [
    field("balance", INT64, "Plucks held."),
    field("currency", STR, "The currency's name."),
    field("symbol", STR, "Its symbol, for display."),
])

model("PluckHistoryEntry", "One movement on the caller's account.", [
    field("transactionId", GUID, "The ledger transaction."),
    field("source", STR, "What it was, e.g. sale.game_access, sale.game_item, service.crew_hosted or grant."),
    field("amount", INT64, "Change to the balance; negative when spent."),
    field("balanceAfter", INT64, "The balance after it."),
    field("fee", INT64, "The platform's commission on a sale."),
    field("gameId", GUID, "The game concerned.", opt=True),
    field("gameName", STR, "That game's name.", opt=True),
    field("itemKey", STR, "The item concerned.", opt=True),
    field("orderId", GUID, "The order that was paid.", opt=True),
    field("counterpartyUserId", GUID, "The other account.", opt=True),
    field("memo", STR, "Human-readable note.", opt=True),
    field("createdAt", TIME, "When it happened."),
])

model("PluckHistoryPage", "A page of movements, newest first.", [
    field("entries", LIST("PluckHistoryEntry"), "The movements."),
    field("nextBefore", TIME, "Pass as Before to read the next page; unset on the last.", opt=True),
])

model("PluckGameAccess", "Whether an account may play a game and what access costs.", [
    field("gameId", GUID, "The game."),
    field("price", INT64, "Price of access; unset for a free game.", opt=True),
    field("hasAccess", BOOL, "Whether the caller may play."),
    field("isOwner", BOOL, "Whether the caller owns the game."),
    field("symbol", STR, "The currency symbol."),
])

model("PluckAccessGrant", "Access to a game, bought.", [
    field("gameId", GUID, "The game."),
    field("pricePaid", INT64, "What was paid."),
    field("grantedAt", TIME, "When access was granted."),
    field("transactionId", GUID, "The ledger transaction.", opt=True),
])

model("PluckItem", "An item a game sells.", [
    field("key", STR, "The item's key."),
    field("name", STR, "Display name."),
    field("price", INT64, "Price in Plucks."),
    field("active", BOOL, "Whether it is for sale."),
])

model("PluckOrder", "A purchase a game asked its player to make.", [
    field("id", GUID, "Order id."),
    field("gameId", GUID, "The game."),
    field("gameName", STR, "The game's name.", opt=True),
    field("userId", GUID, "The player."),
    field("itemKey", STR, "The item."),
    field("itemName", STR, "The item's name when ordered."),
    field("price", INT64, "Price when ordered."),
    field("status", STR, "pending, paid, cancelled or expired."),
    field("createdAt", TIME, "When the game asked."),
    field("expiresAt", TIME, "When it can no longer be confirmed."),
    field("completedAt", TIME, "When it was paid or cancelled.", opt=True),
    field("transactionId", GUID, "The ledger transaction, once paid.", opt=True),
    field("gameSlug", STR, "The game's slug.", opt=True),
    field("note", STR, "The game's note to the player.", opt=True),
    field("deliveredAt", TIME, "When the game's server acknowledged delivery.", opt=True),
])

request("PluckBuyAccessRequest", "Buys access to a game.", [
    field("expectedPrice", INT64, "The price the player agreed to; a different one now is 409 price_changed."),
])

request("PluckAccessPriceRequest", "Prices a game. An unset price makes it free.", [
    field("price", INT64, "Price in Plucks, at least 1; unset for a free game.", opt=True),
])

request("PluckItemRequest", "Creates or replaces an item.", [
    field("name", STR, "Display name, 1 to 80 characters."),
    field("price", INT64, "Price in Plucks, at least 1."),
    field("active", BOOL, "Whether it is for sale (default true).", opt=True),
])

request("PluckOrderCreate", "Asks the player to buy an item.", [
    field("itemKey", STR, "The item's key."),
    field("note", STR, "One line of plain text shown to the player, without links.", opt=True),
])


# ---- The player's wallet ------------------------------------------------------------------------

op("plucks.getBalance", "GET", "me/plucks", client="Plucks", fn="GetBalance",
   doc="Reads the caller's balance.", returns="PluckBalance")

op("plucks.getTransactions", "GET", "me/plucks/transactions", client="Plucks", fn="GetTransactions",
   doc="Reads a page of the caller's movements, newest first.",
   params=[q("before", TIME, "Only movements before this time (a page's nextBefore)."),
           q("limit", INT, "Movements per page (1-100, default 50).")],
   returns="PluckHistoryPage")

op("plucks.buyGameAccess", "POST", "me/plucks/game-access/{gameId}", client="Plucks", fn="BuyGameAccess",
   doc="Buys access to a priced game. Needs an OAuth session (403 otherwise); 402 insufficient_plucks, 409 price_changed, or 409 for a free or owned game.",
   path_docs=GAME, body="PluckBuyAccessRequest", returns="PluckAccessGrant")

op("plucks.getOrders", "GET", "me/plucks/orders", client="Plucks", fn="GetOrders",
   doc="Lists the caller's orders, newest first; by default the pending ones they can still confirm.",
   params=[q("status", STR, "pending (default), paid or cancelled."),
           q("limit", INT, "How many to return (1-100, default 50).")],
   returns=LIST("PluckOrder"))

op("plucks.getOrder", "GET", "me/plucks/orders/{orderId}", client="Plucks", fn="GetOrder",
   doc="Reads one of the caller's orders.", path_docs=ORDER, returns="PluckOrder")

op("plucks.confirmOrder", "POST", "me/plucks/orders/{orderId}/confirm", client="Plucks", fn="ConfirmOrder",
   doc="Pays an order; one already paid is returned unchanged. Needs an OAuth session (403 otherwise); 402 insufficient_plucks, 409 order_cancelled, 410 order_expired or order_unavailable.",
   path_docs=ORDER, returns="PluckOrder")

op("plucks.cancelOrder", "POST", "me/plucks/orders/{orderId}/cancel", client="Plucks", fn="CancelOrder",
   doc="Declines an order. 409 order_paid when it was already paid.",
   path_docs=ORDER, returns="PluckOrder")


# ---- The game's side ----------------------------------------------------------------------------

op("games.getPluckAccess", "GET", "games/{slug}/plucks/access", client="Game", fn="GetPluckAccess", cred="client",
   doc="Reads whether the caller may play this game and what access costs. Minting a launch token for a game not yet bought answers 402 purchase_required.",
   returns="PluckGameAccess")

op("games.getPluckItems", "GET", "games/{slug}/plucks/items", client="Game", fn="GetPluckItems", cred="client-optional",
   doc="Lists the items this game sells. Readable signed out.",
   returns=LIST("PluckItem"))

op("games.createPluckOrder", "POST", "games/{slug}/plucks/orders", client="Game", fn="CreatePluckOrder", cred="client",
   doc="Asks the player to buy an item; they confirm on the platform (Plucks().ConfirmOrder). 404 for an unknown item, 400 invalid_note, 429 too_many_pending_orders.",
   body="PluckOrderCreate", returns="PluckOrder")

op("games.getPluckOrder", "GET", "games/{slug}/plucks/orders/{orderId}", client="Game", fn="GetPluckOrder", cred="client",
   doc="Reads an order this game made for the caller, to learn whether it was paid.",
   path_docs=ORDER, returns="PluckOrder")

op("gameServer.getPluckOrders", "GET", "games/{slug}/server/plucks/orders", client="GameServer", fn="GetPluckOrders", cred="server",
   doc="Lists this game's paid orders, oldest first: the delivery feed. Pass the last completedAt handled as Since.",
   params=[q("since", TIME, "Only orders paid after this time."),
           q("limit", INT, "How many to return (1-500, default 100).")],
   returns=LIST("PluckOrder"))


# ---- The game owner's side ----------------------------------------------------------------------

op("browserGames.setAccessPrice", "PUT", "me/github-games/{gameId}/plucks/access-price", client="BrowserGames", fn="SetAccessPrice",
   doc="Owner: prices the game, or makes it free with an unset price.",
   path_docs=GAME, body="PluckAccessPriceRequest", returns="PluckGameAccess")

op("browserGames.getPluckItems", "GET", "me/github-games/{gameId}/plucks/items", client="BrowserGames", fn="GetPluckItems",
   doc="Owner: lists the game's items, inactive ones included.",
   path_docs=GAME, returns=LIST("PluckItem"))

op("browserGames.putPluckItem", "PUT", "me/github-games/{gameId}/plucks/items/{key}", client="BrowserGames", fn="PutPluckItem",
   doc="Owner: creates or replaces an item. 400 for an unusable key, name or price.",
   path_docs=ITEM, body="PluckItemRequest", returns="PluckItem")

op("browserGames.deletePluckItem", "DELETE", "me/github-games/{gameId}/plucks/items/{key}", client="BrowserGames", fn="DeletePluckItem",
   doc="Owner: deletes an item.", path_docs=ITEM)

op("browserGames.getPluckSales", "GET", "me/github-games/{gameId}/plucks/sales", client="BrowserGames", fn="GetPluckSales",
   doc="Owner: lists paid item orders, newest first.",
   path_docs=GAME,
   params=[q("before", TIME, "Only orders paid before this time."),
           q("limit", INT, "How many to return (1-100, default 50).")],
   returns=LIST("PluckOrder"))
