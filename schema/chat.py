"""Chat: conversations, invitations, read markers and messages (ChatController, spec/chat.html).

Live delivery rides ws/v1/chat. ChatService.BroadcastEvent sends {"type": <event>, "payload": ...}
camelCased; the payload models are declared here so the socket layer decodes them with the same
codecs as REST:
  conversation_created, conversation_renamed, participants_added -> ChatConversation
  new_message, message_updated, message_deleted                  -> ChatMessage
  chat_invite, chat_invite_responded                             -> ChatInvite
  participant_removed                                            -> ChatParticipantRemovedEvent
  conversation_read                                              -> ChatConversationReadEvent
"""
from dsl import *


CONV = {"id": ("ConversationId", "The conversation's id.")}

# ---------------------------------------------------------------------------------------------
# Models
# ---------------------------------------------------------------------------------------------

model("ChatParticipant", "A member of a conversation.", [
    field("userId", GUID, "The member's account id."),
    field("username", STR, "The member's username."),
])

model("ChatConversation", "A conversation as the caller sees it. Also the payload of the conversation_created, "
      "conversation_renamed and participants_added socket events.", [
    field("id", GUID, "Conversation id."),
    field("type", STR, "\"direct\" (1:1) or \"group\"."),
    field("name", STR, "Group name; unset for direct conversations.", opt=True),
    field("createdByUserId", GUID, "Creator of a group conversation; unset for direct conversations.", opt=True),
    field("joinPolicy", STR, "\"open\" (any friend of a member may join) or \"closed\" (invite-only)."),
    field("createdAt", TIME, "When the conversation was created."),
    field("participants", LIST("ChatParticipant"), "Every member, the caller included."),
    field("otherParticipant", "ChatParticipant", "For a direct conversation, the other member; unset for groups.", opt=True),
    field("unreadCount", INT, "Text messages from other members the caller has not read yet."),
])

model("ChatMessage", "One message. Also the payload of the new_message, message_updated and message_deleted "
      "socket events (a leave or removal arrives as a new_message with kind system_leave/system_remove).", [
    field("id", GUID, "Message id."),
    field("conversationId", GUID, "The conversation it belongs to."),
    field("senderId", GUID, "The sender (for a system note, the member whose action it records)."),
    field("senderUsername", STR, "The sender's display name (nickname when set, else username)."),
    field("content", STR, "The text; unset once the message is deleted.", opt=True),
    field("kind", STR, "\"text\" for user messages; \"system_rename\", \"system_leave\" or \"system_remove\" for system notes."),
    field("metadata", MAP(STR), "System-note details (e.g. oldName/newName, actorUsername/actorNickname, "
          "targetUsername/targetNickname); unset for text messages.", opt=True),
    field("sentAt", TIME, "When it was sent."),
    field("editedAt", TIME, "When it was last edited; zero when never edited.", opt=True),
    field("isDeleted", BOOL, "Whether the message has been deleted (tombstoned)."),
])

model("ChatMessagePage", "One page of a conversation's messages, oldest first.", [
    field("conversationId", GUID, "The conversation the page belongs to."),
    field("page", INT, "This page's number (1-based)."),
    field("pageSize", INT, "Items per page (clamped to 1-100)."),
    field("totalCount", INT, "Total messages in the conversation."),
    field("items", LIST("ChatMessage"), "The messages on this page."),
])

model("ChatInvite", "An invitation into a group conversation. Also the payload of the chat_invite and "
      "chat_invite_responded socket events.", [
    field("id", GUID, "Invite id."),
    field("conversationId", GUID, "The conversation invited into."),
    field("conversationName", STR, "The conversation's name, when it has one.", opt=True),
    field("fromUserId", GUID, "Who sent the invite."),
    field("fromUsername", STR, "The sender's display name."),
    field("toUserId", GUID, "Who the invite is for."),
    field("status", STR, "\"pending\", \"accepted\" or \"declined\"."),
    field("createdAt", TIME, "When the invite was sent."),
])

model("ChatJoinableRoom", "An open group room the caller could join (at least one member is their friend).", [
    field("id", GUID, "Conversation id."),
    field("name", STR, "Room name, when it has one.", opt=True),
    field("joinPolicy", STR, "Always \"open\"."),
    field("createdAt", TIME, "When the room was created."),
    field("participants", LIST("ChatParticipant"), "Current members."),
])

model("ChatConversationUnread", "Unread text messages in one conversation.", [
    field("conversationId", GUID, "The conversation."),
    field("count", INT, "Unread text messages in it."),
])

model("ChatUnreadSummary", "The caller's unread text messages, total and per conversation.", [
    field("total", INT, "Unread text messages across all conversations."),
    field("conversations", LIST("ChatConversationUnread"), "Only the conversations with at least one unread message."),
])

model("ChatParticipantRemovedEvent", "Payload of the participant_removed socket event: a member left or was removed "
      "(the departing member receives it too).", [
    field("conversationId", GUID, "The conversation."),
    field("userId", GUID, "The member who is no longer in it."),
])

model("ChatConversationReadEvent", "Payload of the conversation_read socket event, sent to the reader's own sockets "
      "when a conversation is marked read.", [
    field("conversationId", GUID, "The conversation marked read."),
])

request("ChatCreateConversationRequest", "Creates a conversation: one id for a direct conversation (fetched or "
        "created), two or more (or a name or join policy) for a group.", [
    field("participantIds", LIST(GUID), "Friends to include.", opt=True),
    field("name", STR, "Group name.", opt=True),
    field("friendUserId", GUID, "Legacy single-friend form for a direct conversation; used only when participantIds is empty.", opt=True),
    field("joinPolicy", STR, "\"open\" or \"closed\" (the default).", opt=True),
])

request("ChatRenameConversationRequest", "Renames a group conversation.", [
    field("name", STR, "The new name."),
])

request("ChatInviteRequest", "Invites a friend into a group conversation.", [
    field("toUserId", GUID, "The friend to invite."),
])

request("ChatAddParticipantsRequest", "Adds friends to a group conversation.", [
    field("participantIds", LIST(GUID), "The friends to add."),
])

request("ChatMessageContent", "The text of a message to send or the replacement text of an edit.", [
    field("content", STR, "Message text."),
])

# ---------------------------------------------------------------------------------------------
# Operations
# ---------------------------------------------------------------------------------------------

op("chat.createConversation", "POST", "chat/conversations", client="Chat", fn="CreateConversation",
   doc="Creates (or, for a direct conversation, fetches) a conversation with friends. 400 when a participant is not a friend or the name/join policy is invalid; this route answers 401 (not 403) when the service refuses the caller.",
   body="ChatCreateConversationRequest", returns="ChatConversation")

op("chat.renameConversation", "PATCH", "chat/conversations/{id}", client="Chat", fn="RenameConversation", path_docs=CONV,
   doc="Renames a group conversation; any member may, and an attributed system_rename note is posted. 403 for a non-member, 404 for an unknown conversation, 400 for a direct one.",
   body="ChatRenameConversationRequest", returns="ChatConversation")

op("chat.invite", "POST", "chat/conversations/{id}/invites", client="Chat", fn="Invite", path_docs=CONV,
   doc="Invites a friend into a group conversation (the only way into a closed room); a pending invite is reused. 403 for a non-member, 404 for an unknown conversation.",
   body="ChatInviteRequest", returns="ChatInvite")

op("chat.getInvites", "GET", "chat/invites", client="Chat", fn="GetInvites",
   doc="Lists the caller's pending chat invites.", returns=LIST("ChatInvite"))

op("chat.acceptInvite", "POST", "chat/invites/{id}/accept", client="Chat", fn="AcceptInvite",
   path_docs={"id": ("InviteId", "The invite's id.")},
   doc="Accepts an invite and joins the room. 403 when the invite is someone else's, 404 when unknown, 400 when already answered.",
   returns="ChatInvite")

op("chat.declineInvite", "POST", "chat/invites/{id}/decline", client="Chat", fn="DeclineInvite",
   path_docs={"id": ("InviteId", "The invite's id.")},
   doc="Declines an invite. 403 when the invite is someone else's, 404 when unknown, 400 when already answered.",
   returns="ChatInvite")

op("chat.getJoinableRooms", "GET", "chat/rooms/joinable", client="Chat", fn="GetJoinableRooms",
   doc="Lists open group rooms the caller is not in but could join because a friend is a member.",
   returns=LIST("ChatJoinableRoom"))

op("chat.joinRoom", "POST", "chat/conversations/{id}/join", client="Chat", fn="JoinRoom", path_docs=CONV,
   doc="Joins an open group room; the caller must be a friend of a current member (403 otherwise). 404 for an unknown room, 400 for a closed one.",
   returns="ChatConversation")

op("chat.addParticipants", "POST", "chat/conversations/{id}/participants", client="Chat", fn="AddParticipants", path_docs=CONV,
   doc="Adds friends to a group conversation. 403 for a non-member, 404 for an unknown conversation, 400 when a target is not a friend or the conversation is direct.",
   body="ChatAddParticipantsRequest", returns="ChatConversation")

op("chat.removeParticipant", "DELETE", "chat/conversations/{id}/participants/{userId}", client="Chat", fn="RemoveParticipant",
   path_docs={"id": ("ConversationId", "The conversation's id."), "userId": ("UserId", "The member to remove.")},
   doc="Removes a member from a group conversation and posts a system_remove (or, for oneself, system_leave) note. Only the creator may remove others (403); 404 when the conversation or member is unknown.")

op("chat.leaveConversation", "POST", "chat/conversations/{id}/leave", client="Chat", fn="LeaveConversation", path_docs=CONV,
   doc="Leaves a group conversation, posting a system_leave note. 403 for a non-member, 404 for an unknown conversation, 400 for a direct one.")

op("chat.getConversations", "GET", "chat/conversations", client="Chat", fn="GetConversations",
   doc="Lists the caller's conversations.", returns=LIST("ChatConversation"))

op("chat.getConversation", "GET", "chat/conversations/{id}", client="Chat", fn="GetConversation", path_docs=CONV,
   doc="Reads one conversation; 404 when it is unknown or the caller is not a member.", returns="ChatConversation")

op("chat.getUnread", "GET", "chat/unread", client="Chat", fn="GetUnread",
   doc="Reads the caller's unread text-message counts, total and per conversation.", returns="ChatUnreadSummary")

op("chat.markRead", "POST", "chat/conversations/{id}/read", client="Chat", fn="MarkRead", path_docs=CONV,
   doc="Marks every message in a conversation read for the caller; 404 when the caller is not a member.")

op("chat.getMessages", "GET", "chat/conversations/{id}/messages", client="Chat", fn="GetMessages", path_docs=CONV,
   doc="Reads one page of a conversation's messages, oldest first. 403 for a non-member.",
   params=[q("page", INT, "Page number, 1-based (default 1)."),
           q("pageSize", INT, "Messages per page, 1-100 (default 50).")],
   returns=PAGE("ChatMessage"))

op("chat.sendMessage", "POST", "chat/conversations/{id}/messages", client="Chat", fn="SendMessage", path_docs=CONV,
   doc="Sends a text message (201). Rate limited: 429 from the platform limiter, or 400 \"Rate limit exceeded.\" from the service's own window; 403 for a non-member, 400 for invalid content.",
   body="ChatMessageContent", returns="ChatMessage")

op("chat.editMessage", "PUT", "chat/conversations/{conversationId}/messages/{messageId}", client="Chat", fn="EditMessage",
   path_docs={"conversationId": "The conversation's id.", "messageId": "The message's id."},
   doc="Replaces the text of one of the caller's own messages. 403 when it is someone else's, 404 when unknown, 400 for a system note or invalid content; rate limited (429).",
   body="ChatMessageContent", returns="ChatMessage")

op("chat.deleteMessage", "DELETE", "chat/conversations/{conversationId}/messages/{messageId}", client="Chat", fn="DeleteMessage",
   path_docs={"conversationId": "The conversation's id.", "messageId": "The message's id."},
   doc="Deletes (tombstones) one of the caller's own messages. 403 when it is someone else's, 404 when unknown.")
