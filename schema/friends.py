"""Friends: friend requests and the friends list (FriendsController under me/, spec/social.html)."""
from dsl import *


model("FriendRequest", "A pending friend request addressed to the caller.", [
    field("id", GUID, "Request id."),
    field("senderUserId", GUID, "Who sent it."),
    field("senderUsername", STR, "The sender's username."),
    field("createdAt", TIME, "When it was sent."),
])

model("Friend", "A friend, with the presence they let the caller see.", [
    field("userId", GUID, "The friend's account id."),
    field("username", STR, "The friend's username."),
    field("online", BOOL, "Whether the friend is online."),
    field("currentGame", STR, "The game the friend is playing, when visible.", opt=True),
])

request("FriendSendRequest", "Sends a friend request.", [
    field("toUserId", GUID, "The account to befriend."),
])

REQ = {"requestId": "The friend request's id."}

op("friends.sendRequest", "POST", "me/friend-requests", client="Friends", fn="SendRequest",
   doc="Sends a friend request. 400 for an invalid target or when the service refuses it (already friends, already requested, yourself).",
   body="FriendSendRequest")

op("friends.getRequests", "GET", "me/friend-requests", client="Friends", fn="GetRequests",
   doc="Lists the friend requests waiting for the caller's answer.", returns=LIST("FriendRequest"))

op("friends.acceptRequest", "POST", "me/friend-requests/{requestId}/accept", client="Friends", fn="AcceptRequest",
   path_docs=REQ, doc="Accepts a friend request; 400 when it is unknown, not addressed to the caller or already answered.")

op("friends.declineRequest", "POST", "me/friend-requests/{requestId}/decline", client="Friends", fn="DeclineRequest",
   path_docs=REQ, doc="Declines a friend request; 400 when it is unknown, not addressed to the caller or already answered.")

op("friends.removeFriend", "DELETE", "me/friends/{friendUserId}", client="Friends", fn="RemoveFriend",
   path_docs={"friendUserId": "The friend's account id."},
   doc="Removes a friend; 400 when the account is not a friend.")

op("friends.getFriends", "GET", "me/friends", client="Friends", fn="GetFriends",
   doc="Lists the caller's friends with their visible presence.", returns=LIST("Friend"))
