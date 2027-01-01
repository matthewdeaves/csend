/* One copy of shared/chat.c: COPY is its number. */
#define JOIN2(a, b)     a##b
#define JOIN(a, b)      JOIN2(a, b)
#define OWN(name)       JOIN(JOIN(copy, COPY), name)
#define chat_start      OWN(_start)
#define chat_why        OWN(_why)
#define chat_poll       OWN(_poll)
#define chat_say        OWN(_say)
#define chat_result     OWN(_result)
#define chat_waiting    OWN(_waiting)
#define chat_has_room   OWN(_has_room)
#define chat_stop       OWN(_stop)
#define chat_presence   OWN(_presence)
#define chat_is_present OWN(_is_present)
#define chat_name       OWN(_name)

#include "../shared/chat.c"

#include "chat_copies.h"

const ChatCopy JOIN(chat_copy, COPY) = {
    chat_start, chat_poll, chat_say, chat_waiting, chat_has_room, chat_stop,
    chat_is_present, chat_name
};
