// Unit tests for the web companion's command arbiter (src/helpers/linux/WebArbiter.cpp).
//
// The arbiter has no sockets and no clock, so a test plays both sides: the page and the service
// submit commands, the "node" is whatever the test writes with onFrame() between next() and
// closeWindow() (one reply window per command, as MyMesh::loop() and the interface's loop() do).
//
// Run: pio test -e native -f test_web_arbiter

#include <gtest/gtest.h>

#include "helpers/linux/WebArbiter.h"

#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

typedef WebArbiter A;

enum { CMD_APP_START = 1, CMD_GET_CONTACTS = 4, CMD_SYNC = 10, CMD_DEVICE_QUERY = 22, CMD_GET_BY_KEY = 30 };
enum { RC_OK = 0, RC_ERR = 1, RC_CONTACTS_START = 2, RC_CONTACT = 3, RC_END = 4, RC_SELF_INFO = 5, RC_NO_MORE = 10, RC_DEVICE_INFO = 13 };

std::string cmd(int code, const char* more = "") { return std::string(1, (char)code) + more; }

struct Rig {
  A a;
  unsigned long now = 1000;
  std::vector<std::string> log;
  Rig() { a.setLog([this](const std::string& l) { log.push_back(l); }); }

  // the node takes the next command; returns its first byte, or -1 if none
  int take() {
    std::string f;
    if (!a.next(f, now)) return -1;
    return (uint8_t)f[0];
  }
  A::Route frame(int code, const char* more = "") {
    std::string f = cmd(code, more);
    return a.onFrame((const uint8_t*)f.data(), f.size(), now);
  }
  // one whole pass: take a command and answer it with the given codes, then the interface loop closes the window
  int pass(std::initializer_list<int> replies, std::vector<A::Route>* routes = NULL) {
    int c = take();
    if (c < 0) return c;
    for (int r : replies) {
      A::Route x = frame(r);
      if (routes) routes->push_back(x);
    }
    a.closeWindow();
    now += 1;
    return c;
  }
};

}  // namespace

TEST(WebArbiter, PageCommandsAreAnsweredInOrderToThePage) {
  Rig t;
  t.a.pageConnected(1);
  ASSERT_TRUE(t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now));
  ASSERT_TRUE(t.a.submitPage(1, cmd(CMD_APP_START), t.now));
  std::vector<A::Route> r;
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}, &r), CMD_DEVICE_QUERY);
  EXPECT_EQ(t.pass({RC_SELF_INFO}, &r), CMD_APP_START);
  EXPECT_EQ(t.take(), -1);
  ASSERT_EQ(r.size(), 2u);
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
  EXPECT_EQ(r[1], A::ROUTE_PAGE);
}

TEST(WebArbiter, ServiceAndPageTakeTurns) {
  Rig t;
  t.a.pageConnected(1);
  std::vector<int> done;
  auto mk = [&](int tag) { return [&done, tag](const std::vector<std::string>&) { done.push_back(tag); }; };
  for (int i = 0; i < 3; i++) t.a.submitPage(1, cmd(CMD_DEVICE_QUERY, std::string(1, (char)('a' + i)).c_str()), t.now);
  for (int i = 0; i < 3; i++) t.a.submitService(cmd(CMD_SYNC), mk(i), t.now);

  std::string order;
  for (int i = 0; i < 6; i++) {
    std::string f;
    ASSERT_TRUE(t.a.next(f, t.now));
    order += (f[0] == CMD_SYNC) ? 'S' : 'P';
    t.a.closeWindow();
  }
  EXPECT_TRUE(order == "PSPSPS" || order == "SPSPSP") << order;
  EXPECT_EQ(done.size(), 3u);
  EXPECT_EQ(done[0], 0);   // each queue keeps its own order
  EXPECT_EQ(done[2], 2);
}

TEST(WebArbiter, OneQueueDoesNotWaitForTheOther) {
  Rig t;
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) {}, t.now);
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) {}, t.now);
  EXPECT_EQ(t.pass({RC_NO_MORE}), CMD_SYNC);
  EXPECT_EQ(t.pass({RC_NO_MORE}), CMD_SYNC);
  EXPECT_EQ(t.take(), -1);
}

TEST(WebArbiter, PushesInterleavedWithRepliesAreNeverReplies) {
  Rig t;
  t.a.pageConnected(1);
  std::vector<std::string> got;
  t.a.submitService(cmd(CMD_SYNC), [&got](const std::vector<std::string>& r) { got = r; }, t.now);
  ASSERT_EQ(t.take(), CMD_SYNC);
  EXPECT_EQ(t.frame(0x88), A::ROUTE_PUSH);   // a packet heard while the node answers
  EXPECT_EQ(t.frame(RC_NO_MORE), A::ROUTE_SERVICE);
  EXPECT_EQ(t.frame(0x83), A::ROUTE_PUSH);
  t.a.closeWindow();
  ASSERT_EQ(got.size(), 1u);
  EXPECT_EQ((uint8_t)got[0][0], RC_NO_MORE);
  // and a push outside a window is a push too
  EXPECT_EQ(t.frame(0x82), A::ROUTE_PUSH);
  EXPECT_EQ(t.a.unexpectedCount(), 0u);
}

TEST(WebArbiter, ServiceCommandWithNoReplyCompletesWithEmptyReplies) {
  Rig t;
  bool called = false;
  size_t n = 99;
  t.a.submitService(cmd(19, "reboot"), [&](const std::vector<std::string>& r) { called = true; n = r.size(); }, t.now);
  EXPECT_EQ(t.pass({}), 19);
  EXPECT_TRUE(called);
  EXPECT_EQ(n, 0u);
}

TEST(WebArbiter, ReplyCode3InsideAWindowIsNotStreamData) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_BY_KEY, "key"), t.now);
  std::vector<A::Route> r;
  EXPECT_EQ(t.pass({RC_CONTACT}, &r), CMD_GET_BY_KEY);
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
  EXPECT_FALSE(t.a.streamRunning());
  // so a later GET_CONTACTS is not held
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  EXPECT_EQ(t.take(), CMD_GET_CONTACTS);
}

TEST(WebArbiter, ContactStreamBelongsToThePageThatAsked) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  EXPECT_EQ(t.pass({RC_CONTACTS_START}), CMD_GET_CONTACTS);
  EXPECT_TRUE(t.a.streamRunning());
  EXPECT_TRUE(t.a.pageStreamLive());
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_PAGE);
  EXPECT_FALSE(t.a.streamRunning());
  EXPECT_FALSE(t.a.pageStreamLive());
  EXPECT_EQ(t.a.unexpectedCount(), 0u);
}

TEST(WebArbiter, ERR4ForGetContactsIsNotAStream) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  EXPECT_EQ(t.pass({RC_ERR}), CMD_GET_CONTACTS);
  EXPECT_FALSE(t.a.streamRunning());
}

TEST(WebArbiter, StreamWithNothingToSendEndsAtOnce) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_PAGE);
  EXPECT_FALSE(t.a.streamRunning());
}

TEST(WebArbiter, AppStartAndGetContactsWaitForARunningStream) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.a.submitPage(1, cmd(CMD_APP_START), t.now);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now);   // queued behind them: stays behind them
  EXPECT_EQ(t.take(), -1);
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);
  EXPECT_EQ(t.take(), -1);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_PAGE);
  EXPECT_EQ(t.pass({RC_SELF_INFO}), CMD_APP_START);
  EXPECT_EQ(t.pass({RC_CONTACTS_START}), CMD_GET_CONTACTS);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_PAGE);
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}), CMD_DEVICE_QUERY);
}

TEST(WebArbiter, OtherCommandsRunDuringAStream) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now);
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);
  std::vector<A::Route> r;
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}, &r), CMD_DEVICE_QUERY);
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);   // and the stream goes on afterwards
}

TEST(WebArbiter, HeldCommandOfOneQueueDoesNotBlockTheOther) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.a.submitPage(1, cmd(CMD_APP_START), t.now);
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) {}, t.now);
  EXPECT_EQ(t.pass({RC_NO_MORE}), CMD_SYNC);
  EXPECT_EQ(t.take(), -1);
}

TEST(WebArbiter, PageGoneMidStreamFramesAreDiscardedAndTheNextPageIsAnsweredCorrectly) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);

  t.a.pageGone(1);                 // closed
  EXPECT_FALSE(t.a.pageStreamLive());
  t.a.pageConnected(2);            // the reload
  EXPECT_FALSE(t.a.pageStreamLive());
  EXPECT_TRUE(t.a.streamRunning());

  // the new page's start-up, sent back to back
  t.a.submitPage(2, cmd(CMD_DEVICE_QUERY), t.now);
  t.a.submitPage(2, cmd(CMD_APP_START), t.now);
  t.a.submitPage(2, cmd(CMD_GET_CONTACTS), t.now);

  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_DROP);
  std::vector<A::Route> r;
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}, &r), CMD_DEVICE_QUERY);   // answered in its own window, to the new page
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_DROP);
  EXPECT_EQ(t.take(), -1);                                   // APP_START waits for the old stream
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_DROP);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_DROP);
  EXPECT_EQ(t.pass({RC_SELF_INFO}), CMD_APP_START);
  r.clear();
  EXPECT_EQ(t.pass({RC_CONTACTS_START}, &r), CMD_GET_CONTACTS);
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
  EXPECT_TRUE(t.a.pageStreamLive());                         // the new stream is the new page's
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_PAGE);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_PAGE);
  EXPECT_EQ(t.a.unexpectedCount(), 0u);
}

TEST(WebArbiter, TakeoverWithoutAGoneEventDiscardsTheOldStreamToo) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.a.pageConnected(2);   // the old session is retired, closeConn comes later
  EXPECT_FALSE(t.a.pageStreamLive());
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_DROP);
  t.a.pageGone(1);        // late, and for a session that is already replaced: changes nothing
  EXPECT_EQ(t.a.pageSession(), 2u);
}

TEST(WebArbiter, PageGoneWithCommandsQueuedDropsThemAndKeepsServiceCommands) {
  Rig t;
  t.a.pageConnected(1);
  for (int i = 0; i < 5; i++) t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now);
  bool svc = false;
  t.a.submitService(cmd(CMD_SYNC), [&](const std::vector<std::string>&) { svc = true; }, t.now);
  t.a.pageGone(1);
  EXPECT_EQ(t.a.pageQueued(), 0u);
  EXPECT_FALSE(t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now));   // nobody to answer
  EXPECT_EQ(t.pass({RC_NO_MORE}), CMD_SYNC);
  EXPECT_TRUE(svc);
  EXPECT_EQ(t.take(), -1);
}

TEST(WebArbiter, CommandsOfAReplacedSessionAreNeverHandedOut) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now);
  t.a.pageConnected(2);
  EXPECT_EQ(t.take(), -1);
  EXPECT_FALSE(t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now));   // a late frame from the old socket
  EXPECT_TRUE(t.a.submitPage(2, cmd(CMD_DEVICE_QUERY), t.now));
}

TEST(WebArbiter, ReplyToAPageThatLeftInsideItsWindowIsOrphaned) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_SYNC), t.now);
  ASSERT_EQ(t.take(), CMD_SYNC);
  t.a.pageGone(1);
  EXPECT_EQ(t.frame(7), A::ROUTE_ORPHAN);   // a message the node already took out of its queue
  t.a.closeWindow();
  // and it is not mistaken for a reply to someone else
  t.a.pageConnected(2);
  t.a.submitPage(2, cmd(CMD_DEVICE_QUERY), t.now);
  std::vector<A::Route> r;
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}, &r), CMD_DEVICE_QUERY);
  EXPECT_EQ(r[0], A::ROUTE_PAGE);
}

TEST(WebArbiter, ReplyToAPageThatWasReplacedInsideItsWindowIsOrphaned) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_SYNC), t.now);
  ASSERT_EQ(t.take(), CMD_SYNC);
  t.a.pageConnected(2);                     // takeover while the old page's command is in its window
  EXPECT_EQ(t.frame(7), A::ROUTE_ORPHAN);
  t.a.closeWindow();
}

TEST(WebArbiter, DroppedServiceSyncOnPageConnect) {
  Rig t;
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) { FAIL() << "dropped command completed"; }, t.now);
  t.a.submitService(cmd(CMD_DEVICE_QUERY), [](const std::vector<std::string>&) {}, t.now);
  EXPECT_TRUE(t.a.serviceHas(CMD_SYNC));
  t.a.dropServiceQueued(CMD_SYNC);
  EXPECT_FALSE(t.a.serviceHas(CMD_SYNC));
  EXPECT_EQ(t.pass({RC_DEVICE_INFO}), CMD_DEVICE_QUERY);
}

TEST(WebArbiter, ServiceHasCountsTheOpenWindow) {
  Rig t;
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) {}, t.now);
  ASSERT_EQ(t.take(), CMD_SYNC);
  EXPECT_TRUE(t.a.serviceHas(CMD_SYNC));
  t.a.closeWindow();
  EXPECT_FALSE(t.a.serviceHas(CMD_SYNC));
}

TEST(WebArbiter, ServiceCallbackMayQueueAnotherCommand) {
  Rig t;
  int runs = 0;
  std::function<void(const std::vector<std::string>&)> again = [&](const std::vector<std::string>&) {
    if (++runs < 3) t.a.submitService(cmd(CMD_SYNC), again, t.now);
  };
  t.a.submitService(cmd(CMD_SYNC), again, t.now);
  while (t.pass({RC_NO_MORE}) >= 0) {}
  EXPECT_EQ(runs, 3);
}

TEST(WebArbiter, UnexpectedFrameIsReportedAndLoggedOncePerMinute) {
  Rig t;
  EXPECT_EQ(t.frame(RC_OK), A::ROUTE_UNEXPECTED);
  EXPECT_EQ(t.frame(RC_ERR), A::ROUTE_UNEXPECTED);
  EXPECT_EQ(t.a.unexpectedCount(), 2u);
  ASSERT_EQ(t.log.size(), 1u);
  EXPECT_NE(t.log[0].find("unexpected frame"), std::string::npos);
  t.now += 61000;
  t.frame(RC_OK);
  EXPECT_EQ(t.log.size(), 2u);
  // stream data with no stream running is unexpected as well
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_UNEXPECTED);
}

TEST(WebArbiter, PageCommandThatWaitedTooLongIsDropped) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.a.submitPage(1, cmd(CMD_APP_START), t.now);
  t.now += 31000;
  EXPECT_EQ(t.take(), -1);
  EXPECT_EQ(t.a.pageQueued(), 0u);
  ASSERT_EQ(t.log.size(), 1u);
  EXPECT_NE(t.log[0].find("waited too long"), std::string::npos);
}

TEST(WebArbiter, PageQueueIsBounded) {
  Rig t;
  t.a.pageConnected(1);
  for (int i = 0; i < 32; i++) EXPECT_TRUE(t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now));
  EXPECT_FALSE(t.a.submitPage(1, cmd(CMD_DEVICE_QUERY), t.now));
}

TEST(WebArbiter, SilentStreamIsEndedByTheWatchdog) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  EXPECT_FALSE(t.a.checkStreamWatchdog(t.now + 60000));
  EXPECT_TRUE(t.a.checkStreamWatchdog(t.now + 130000));
  EXPECT_FALSE(t.a.streamRunning());
  // a stream that keeps talking is left alone
  t.a.submitPage(1, cmd(CMD_GET_CONTACTS), t.now);
  t.pass({RC_CONTACTS_START});
  t.now += 100000;
  t.frame(RC_CONTACT);
  EXPECT_FALSE(t.a.checkStreamWatchdog(t.now + 100000));
}

TEST(WebArbiter, ServiceOwnedStreamIsNeverTheBackPressureOfAPage) {
  Rig t;
  t.a.pageConnected(1);
  t.a.submitService(cmd(CMD_GET_CONTACTS), [](const std::vector<std::string>&) {}, t.now);
  t.pass({RC_CONTACTS_START});
  EXPECT_TRUE(t.a.streamRunning());
  EXPECT_FALSE(t.a.pageStreamLive());
  EXPECT_EQ(t.frame(RC_CONTACT), A::ROUTE_STREAM_SERVICE);
  EXPECT_EQ(t.frame(RC_END), A::ROUTE_STREAM_SERVICE);
}

TEST(WebArbiter, ObserverHearsAPagesCommandAndItsReplies) {
  Rig t;
  std::vector<std::string> seen_cmd;
  std::vector<std::vector<std::string> > seen_replies;
  t.a.setObserver([&](const std::string& f, const std::vector<std::string>& r) { seen_cmd.push_back(f); seen_replies.push_back(r); });
  t.a.pageConnected(1);
  t.a.submitPage(1, cmd(CMD_DEVICE_QUERY, "x"), t.now);
  t.a.submitService(cmd(CMD_SYNC), [](const std::vector<std::string>&) {}, t.now);
  t.pass({RC_DEVICE_INFO});
  t.pass({RC_NO_MORE});   // the service's: not the observer's business
  ASSERT_EQ(1u, seen_cmd.size());
  EXPECT_EQ(cmd(CMD_DEVICE_QUERY, "x"), seen_cmd[0]);
  ASSERT_EQ(1u, seen_replies[0].size());
  EXPECT_EQ((char)RC_DEVICE_INFO, seen_replies[0][0][0]);
  // a page that has gone: its command is still answered, and the observer hears it
  t.a.submitPage(1, cmd(CMD_APP_START), t.now);
  int c = t.take();
  EXPECT_EQ(CMD_APP_START, c);
  t.a.pageGone(1);
  t.frame(RC_OK);
  t.a.closeWindow();
  ASSERT_EQ(2u, seen_cmd.size());
  EXPECT_EQ((char)RC_OK, seen_replies[1][0][0]);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
