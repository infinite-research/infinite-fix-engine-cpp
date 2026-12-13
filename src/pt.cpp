/* -*- C++ -*- */

/****************************************************************************
** Copyright (c) 2001-2014
**
** This file is part of the QuickFIX FIX Engine
**
** This file may be distributed under the terms of the quickfixengine.org
** license as defined by quickfixengine.org and appearing in the file
** LICENSE included in the packaging of this file.
**
** This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING THE
** WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
**
** See http://www.quickfixengine.org/LICENSE for licensing information.
**
** Contact ask@quickfixengine.org if any conditions of this licensing are
** not clear to you.
**
****************************************************************************/

#include "FixFields.h"
#ifdef _MSC_VER
#pragma warning(disable : 4503 4355 4786)
#include "stdafx.h"
#else
#include "config.h"
#endif

#include "DataDictionary.h"
#include "FieldConvertors.h"
#include "FileStore.h"
#include "Message.h"
#include "MessageStore.h"
#include "Session.h"
#include "SessionID.h"
#include "SocketAcceptor.h"
#include "SocketInitiator.h"
#include "ThreadedSocketAcceptor.h"
#include "ThreadedSocketInitiator.h"
#include "Utility.h"
#include "Values.h"
#include "fix42/Heartbeat.h"
#include "fix42/NewOrderSingle.h"
#include "fix42/QuoteRequest.h"
#include "scope_guard.hpp"

#include "TestHelper.h"
#include "catch_amalgamated.hpp"

#include <atomic>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

static FIX42::NewOrderSingle makeNewOrderSingle() {
  FIX::ClOrdID clOrdID("ORDERID");
  FIX::HandlInst handlInst('1');
  FIX::Symbol symbol("LNUX");
  FIX::Side side(FIX::Side_BUY);
  FIX::TransactTime transactTime = FIX::TransactTime::now();
  FIX::OrdType ordType(FIX::OrdType_MARKET);
  return FIX42::NewOrderSingle(clOrdID, handlInst, symbol, side, transactTime, ordType);
}

static FIX42::QuoteRequest makeQuoteRequest() {
  FIX42::QuoteRequest message(FIX::QuoteReqID("1"));
  FIX42::QuoteRequest::NoRelatedSym noRelatedSym;
  for (int i = 1; i <= 10; ++i) {
    noRelatedSym.set(FIX::Symbol("IBM"));
    noRelatedSym.set(FIX::MaturityMonthYear());
    noRelatedSym.set(FIX::PutOrCall(FIX::PutOrCall_PUT));
    noRelatedSym.set(FIX::StrikePrice(120));
    noRelatedSym.set(FIX::Side(FIX::Side_BUY));
    noRelatedSym.set(FIX::OrderQty(100));
    noRelatedSym.set(FIX::Currency("USD"));
    noRelatedSym.set(FIX::OrdType(FIX::OrdType_MARKET));
    message.addGroup(noRelatedSym);
    noRelatedSym.clear();
  }
  return message;
}

TEST_CASE("TypeConversions", "[benchmark]") {
  // Catch2 consumes the result, but the compiler can still fold a conversion of a literal.
  BENCHMARK("IntegerToString") {
    int value = 1234;
    Catch::Benchmark::deoptimize_value(value);
    return FIX::IntConvertor::convert(value);
  };

  BENCHMARK("StringToInteger") {
    std::string value("1234");
    Catch::Benchmark::deoptimize_value(value);
    return FIX::IntConvertor::convert(value);
  };

  BENCHMARK("DoubleToString") {
    double value = 123.45;
    Catch::Benchmark::deoptimize_value(value);
    return FIX::DoubleConvertor::convert(value);
  };

  BENCHMARK("StringToDouble") {
    std::string value("123.45");
    Catch::Benchmark::deoptimize_value(value);
    return FIX::DoubleConvertor::convert(value);
  };
}

TEST_CASE("HeartbeatMessage", "[benchmark]") {
  FIX::DataDictionary dataDictionary(FIX::TestSettings::pathForSpec("FIX42"));
  FIX42::Heartbeat message;
  std::string serialized = message.toString();

  BENCHMARK("Create") { return FIX42::Heartbeat(); };

  BENCHMARK("IdentifyType") { return FIX::identifyType(serialized); };

  BENCHMARK("Serialize") { return message.toString(); };

  BENCHMARK("Deserialize") { return message.setString(serialized, false, &dataDictionary); };

  BENCHMARK("DeserializeAndValidate") { return message.setString(serialized, true, &dataDictionary); };
}

TEST_CASE("NewOrderSingleMessage", "[benchmark]") {
  FIX::DataDictionary dataDictionary(FIX::TestSettings::pathForSpec("FIX42"));
  FIX42::NewOrderSingle message = makeNewOrderSingle();
  std::string serialized = message.toString();

  BENCHMARK("Create") { return makeNewOrderSingle(); };

  BENCHMARK("Serialize") { return message.toString(); };

  BENCHMARK("Deserialize") { return message.setString(serialized, false, &dataDictionary); };

  BENCHMARK("DeserializeAndValidate") { return message.setString(serialized, true, &dataDictionary); };
}

TEST_CASE("QuoteRequestMessage", "[benchmark]") {
  FIX::DataDictionary dataDictionary(FIX::TestSettings::pathForSpec("FIX42"));
  FIX42::QuoteRequest message = makeQuoteRequest();
  FIX42::QuoteRequest::NoRelatedSym group;
  std::string serialized = message.toString();

  BENCHMARK("Create") { return makeQuoteRequest(); };

  BENCHMARK("Serialize") { return message.toString(); };

  BENCHMARK("Deserialize") { return message.setString(serialized, false, &dataDictionary); };

  BENCHMARK("DeserializeAndValidate") { return message.setString(serialized, true, &dataDictionary); };

  BENCHMARK("ReadFields") {
    FIX::Symbol symbol;
    FIX::MaturityMonthYear maturityMonthYear;
    FIX::PutOrCall putOrCall;
    FIX::StrikePrice strikePrice;
    FIX::Side side;
    FIX::OrderQty orderQty;
    FIX::Currency currency;
    FIX::OrdType ordType;
    FIX::NoRelatedSym noRelatedSym;
    message.get(noRelatedSym);
    int count = noRelatedSym;
    for (int k = 1; k <= count; ++k) {
      message.getGroup(k, group);
      group.get(symbol);
      group.get(maturityMonthYear);
      group.get(putOrCall);
      group.get(strikePrice);
      group.get(side);
      group.get(orderQty);
      group.get(currency);
      group.get(ordType);
    }
    return noRelatedSym;
  };
}

TEST_CASE("Validation", "[benchmark]") {
  FIX::DataDictionary dataDictionary(FIX::TestSettings::pathForSpec("FIX42"));
  FIX::DataDictionary emptyDataDictionary;

  FIX42::NewOrderSingle newOrderSingle = makeNewOrderSingle();
  newOrderSingle.getHeader().set(FIX::SenderCompID("SENDER"));
  newOrderSingle.getHeader().set(FIX::TargetCompID("TARGET"));
  newOrderSingle.getHeader().set(FIX::MsgSeqNum(1));
  newOrderSingle.getHeader().set(FIX::SendingTime::now());
  newOrderSingle.getHeader().set(FIX::BodyLength(newOrderSingle.calculateLength()));
  newOrderSingle.getTrailer().set(FIX::CheckSum(newOrderSingle.checkSum()));

  FIX42::QuoteRequest quoteRequest = makeQuoteRequest();
  quoteRequest.getHeader().set(FIX::SenderCompID("SENDER"));
  quoteRequest.getHeader().set(FIX::TargetCompID("TARGET"));
  quoteRequest.getHeader().set(FIX::MsgSeqNum(1));
  quoteRequest.getHeader().set(FIX::SendingTime::now());
  quoteRequest.getHeader().set(FIX::BodyLength(quoteRequest.calculateLength()));
  quoteRequest.getTrailer().set(FIX::CheckSum(quoteRequest.checkSum()));

  BENCHMARK("ValidateNewOrderSingle") { emptyDataDictionary.validate(newOrderSingle); };

  BENCHMARK("ValidateDictNewOrderSingle") { dataDictionary.validate(newOrderSingle); };

  BENCHMARK("ValidateQuoteRequest") { emptyDataDictionary.validate(quoteRequest); };

  BENCHMARK("ValidateDictQuoteRequest") { dataDictionary.validate(quoteRequest); };
}

TEST_CASE("FileStore", "[benchmark]") {
  FIX::BeginString beginString(FIX::BeginString_FIX42);
  FIX::SenderCompID senderCompID("SENDER");
  FIX::TargetCompID targetCompID("TARGET");
  FIX::SessionID sessionID(beginString, senderCompID, targetCompID);

  FIX42::NewOrderSingle message = makeNewOrderSingle();
  message.getHeader().set(FIX::MsgSeqNum(1));
  std::string messageString = message.toString();

  BENCHMARK_ADVANCED("StoreNewOrderSingle")(Catch::Benchmark::Chronometer meter) {
    FIX::FileStore store(FIX::UtcTimeStamp::now(), "store", sessionID);
    store.reset(FIX::UtcTimeStamp::now());
    int seq = 0;
    meter.measure([&] { store.set(++seq, messageString); });
    store.reset(FIX::UtcTimeStamp::now());
  };
}

static unsigned short s_networkBenchmarkPort = 54322;

class NetworkBenchmarkApplication : public FIX::NullApplication {
public:
  std::atomic<int> received{0};
  void fromApp(const FIX::Message &, const FIX::SessionID &)
      EXCEPT(FIX::FieldNotFound, FIX::IncorrectDataFormat, FIX::IncorrectTagValue, FIX::UnsupportedMessageType) {
    received.fetch_add(1, std::memory_order_relaxed);
  }
};

static std::string makeSocketConfig(
    unsigned short port,
    const std::string &serverCompID,
    const std::string &clientCompID) {
  std::ostringstream stream;
  stream << "[DEFAULT]\n"
         << "SocketConnectHost=127.0.0.1\n"
         << "SocketConnectPort=" << port << "\n"
         << "SocketAcceptAddress=127.0.0.1\n"
         << "SocketAcceptPort=" << port << "\n"
         << "SocketReuseAddress=Y\n"
         << "StartTime=00:00:00\n"
         << "EndTime=00:00:00\n"
         << "UseDataDictionary=N\n"
         << "BeginString=FIX.4.2\n"
         << "PersistMessages=N\n"
         << "[SESSION]\n"
         << "ConnectionType=acceptor\n"
         << "SenderCompID=" << serverCompID << "\n"
         << "TargetCompID=" << clientCompID << "\n"
         << "[SESSION]\n"
         << "ConnectionType=initiator\n"
         << "SenderCompID=" << clientCompID << "\n"
         << "TargetCompID=" << serverCompID << "\n"
         << "HeartBtInt=30\n";
  return stream.str();
}

template <typename Ready>
static void waitUntil(Ready ready, std::chrono::steady_clock::duration timeout, const char *failure) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!ready()) {
    if (std::chrono::steady_clock::now() >= deadline) {
      throw std::runtime_error(failure);
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
}

template <typename Send>
static int sendAndWait(Send send, const std::atomic<int> &received, std::chrono::steady_clock::duration timeout) {
  const int expected = received.load(std::memory_order_relaxed) + 1;
  if (!send()) {
    throw std::runtime_error("SendMessage: sendToTarget returned false");
  }
  waitUntil(
      [&] { return received.load(std::memory_order_relaxed) >= expected; },
      timeout,
      "SendMessage: receive timed out");
  return received.load(std::memory_order_relaxed);
}

template <typename Acceptor, typename Initiator>
static void networkBenchmark(unsigned short port, const std::string &server, const std::string &client) {
  INFO("FIX.4.2 " << client << " -> " << server << " on 127.0.0.1:" << port);
  NetworkBenchmarkApplication application;
  FIX::MemoryStoreFactory storeFactory;
  std::istringstream configStream(makeSocketConfig(port, server, client));
  FIX::SessionSettings settings(configStream);
  Acceptor acceptor(application, storeFactory, settings);
  acceptor.start();
  auto stopAcceptor = sg::make_scope_guard([&] { acceptor.stop(true); });
  Initiator initiator(application, storeFactory, settings);
  initiator.start();
  auto stopInitiator = sg::make_scope_guard([&] { initiator.stop(true); });

  constexpr auto timeout = std::chrono::seconds(5);
  waitUntil([&] { return acceptor.isLoggedOn() && initiator.isLoggedOn(); }, timeout, "FIX logon timed out");
  FIX::SessionID sessionID("FIX.4.2", client, server);
  FIX42::NewOrderSingle message = makeNewOrderSingle();
  // Catch2 rethrows ordinary exceptions from BENCHMARK, failing the test on the first missed delivery.
  BENCHMARK("SendMessage") {
    return sendAndWait([&] { return FIX::Session::sendToTarget(message, sessionID); }, application.received, timeout);
  };
}

TEST_CASE("Socket", "[benchmark][network]") {
  networkBenchmark<FIX::SocketAcceptor, FIX::SocketInitiator>(s_networkBenchmarkPort, "SERVER", "CLIENT");
}

TEST_CASE("ThreadedSocket", "[benchmark][network]") {
  networkBenchmark<FIX::ThreadedSocketAcceptor, FIX::ThreadedSocketInitiator>(
      static_cast<unsigned short>(s_networkBenchmarkPort + 1),
      "TSERVER",
      "TCLIENT");
}

TEST_CASE("NetworkBenchmarkWaitBounds", "[network-wait-regression]") {
  std::atomic<int> received{0};
  constexpr auto expired = std::chrono::seconds(0);
  REQUIRE_THROWS_WITH(waitUntil([] { return false; }, expired, "FIX logon timed out"), "FIX logon timed out");
  REQUIRE_THROWS_WITH(sendAndWait([] { return false; }, received, expired), "SendMessage: sendToTarget returned false");
  REQUIRE_THROWS_WITH(sendAndWait([] { return true; }, received, expired), "SendMessage: receive timed out");
  REQUIRE(sendAndWait([&] { return ++received == 1; }, received, expired) == 1);
}

int main(int argc, char **argv) {
  Catch::Session session;
  auto &cli = session.cli();
  auto newCli = cli
                | Catch::Clara::Opt(
                    [](std::string path) { FIX::TestSettings::specPath = path; },
                    "path")["--quickfix-spec-path"]("QuickFIX spec path (required for message benchmarks)")
                | Catch::Clara::Opt(
                    [](int port) { s_networkBenchmarkPort = static_cast<unsigned short>(port); },
                    "port")["--port"]("Port for network benchmarks (default: 54322)");
  session.cli(newCli);
  return session.run(argc, argv);
}
