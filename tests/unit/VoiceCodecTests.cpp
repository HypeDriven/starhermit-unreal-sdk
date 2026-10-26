// Voice protocol v2: every codec checked against the test vectors spec/voice-protocol.html pins
// ("every implementation - relay, desktop, web - pins these"), plus the UDP datagram crypto.
#include "TestFramework.h"
#include "Sha256.h"

#include "Core/StarhermitText.h"
#include "Voice/StarhermitVoiceCodec.h"
#include "Voice/StarhermitVoiceUdp.h"

#include <cmath>

namespace
{
	TArray<int16> SpecInput()
	{
		// s[n] = round(9000 sin(2 pi 440 n / 16000) + 3000 sin(2 pi 1250 n / 16000))
		TArray<int16> S;
		for (int N = 0; N < 320; ++N)
		{
			const double V = 9000.0 * std::sin(2 * M_PI * 440 * N / 16000.0) + 3000.0 * std::sin(2 * M_PI * 1250 * N / 16000.0);
			S.Add(static_cast<int16>(std::lround(V)));
		}
		return S;
	}

	std::string PcmSha(const TArray<int16>& Samples)
	{
		std::vector<uint8_t> Bytes;
		for (int16 V : Samples) { Bytes.push_back(static_cast<uint8_t>(V & 0xFF)); Bytes.push_back(static_cast<uint8_t>((static_cast<uint16>(V) >> 8) & 0xFF)); }
		return Sha256Hex(Bytes.data(), Bytes.size());
	}

	std::string ShaOf(const TArray<uint8>& Bytes) { return Sha256Hex(Bytes.GetData(), static_cast<size_t>(Bytes.Num())); }
}

TEST(VoiceCodec, SpecInputMatchesItsPinnedHash)
{
	const TArray<int16> S = SpecInput();
	const int16 First[8] = {0, 2962, 5543, 7445, 8508, 8747, 8332, 7548};
	for (int I = 0; I < 8; ++I) CHECK_EQ(S[I], First[I]);
	CHECK(PcmSha(S) == "f2cda3cc4dd7f9c48c891f769c3611c9661bbc5a740dacad802ceac639464b52");
}

TEST(VoiceCodec, UlawMatchesSpecVectors)
{
	const TArray<int16> S = SpecInput();
	int32 Index = 0;
	const TArray<uint8> Payload = FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec::Ulaw16, S.GetData(), Index);
	CHECK_EQ(Payload.Num(), 320);
	CHECK(ShaOf(Payload) == "744f069d683b7b77e998eafdb90c75ce13ada7ea72eed13a6491b8b53d20e77d");
	CHECK(HexOf(Payload.GetData(), 16) == "ffb7a9a29f9e9fa1a5a7a8a7a5a2a1a2");
	TArray<int16> Decoded;
	REQUIRE(FStarhermitVoiceCodecs::Decode(EStarhermitVoiceCodec::Ulaw16, Payload.GetData(), Payload.Num(), Decoded));
	CHECK(PcmSha(Decoded) == "7f6963ad517aeec91e49e9570db049e8eca15b9739669a4d128d2fb1bc6c8bc2");
	CHECK_EQ(Decoded[1], 3004);
	CHECK_EQ(Decoded[2], 5628);
	CHECK_EQ(Decoded[3], 7420);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(0), 0xff);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(-1), 0x7f);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(32767), 0x80);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(-32768), 0x00);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(100), 0xf2);
	CHECK_EQ(FStarhermitVoiceCodecs::UlawEncode(-100), 0x72);
}

TEST(VoiceCodec, Adpcm16MatchesSpecVectors)
{
	const TArray<int16> S = SpecInput();
	int32 Index = 0;
	const TArray<uint8> Payload = FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec::Adpcm16, S.GetData(), Index);
	CHECK_EQ(Payload.Num(), 164);
	CHECK(ShaOf(Payload) == "021a2b6718382fb6ad0f0f8ff50e563a43901d58bef4eed0f0116722881f85cc");
	CHECK(HexOf(Payload.GetData(), 16) == "000000007077777707800191cacdbb9a");
	CHECK_EQ(Index, 57);
	TArray<int16> Decoded;
	REQUIRE(FStarhermitVoiceCodecs::Decode(EStarhermitVoiceCodec::Adpcm16, Payload.GetData(), Payload.Num(), Decoded));
	CHECK(PcmSha(Decoded) == "2d1fb690f6749cb725f67f779319def67f09b22f98af6db0f470443f91ef457a");
	const int16 First[8] = {0, 11, 41, 104, 240, 533, 1164, 2521};
	for (int I = 0; I < 8; ++I) CHECK_EQ(Decoded[I], First[I]);
}

TEST(VoiceCodec, Adpcm8MatchesSpecVectors)
{
	const TArray<int16> S = SpecInput();
	int32 Index = 0;
	const TArray<uint8> Payload = FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec::Adpcm8, S.GetData(), Index);
	CHECK_EQ(Payload.Num(), 84);
	CHECK(HexOf(Payload.GetData(), static_cast<size_t>(Payload.Num())) ==
		"c905000070777777f3bf1881187303a80998be8b2382413691bb89e9ac2024004204c99b88db0a44121833b1bf8a98ab6134812812ecab18981a46138910b8bf8a11885135808a08ebac1012185413aa8ba8ce0a");
	CHECK_EQ(Index, 67);
	TArray<int16> Decoded;
	REQUIRE(FStarhermitVoiceCodecs::Decode(EStarhermitVoiceCodec::Adpcm8, Payload.GetData(), Payload.Num(), Decoded));
	CHECK(PcmSha(Decoded) == "65907a3ec556c9bfeda885044821edc38ba6696479908000a6758d0f4b0f8054");
	const int16 First[4] = {1481, 1486, 1492, 1507};
	for (int I = 0; I < 4; ++I) CHECK_EQ(Decoded[I], First[I]);
}

TEST(VoiceCodec, FrameHeaderRoundTripAndValidation)
{
	const TArray<int16> S = SpecInput();
	FStarhermitVoiceFrameHeader Header;
	Header.Codec = EStarhermitVoiceCodec::Adpcm16;
	Header.bMarker = true;
	Header.Sequence = 65535;
	int32 Index = 0;
	const TArray<uint8> Frame = FStarhermitVoiceCodecs::EncodeFrame(Header, S.GetData(), Index);
	CHECK_EQ(Frame.Num(), 4 + 164);
	CHECK_EQ(Frame[0], 2);
	CHECK_EQ(Frame[1], 0x82);
	FStarhermitVoiceFrameHeader Parsed;
	const uint8* Payload = nullptr;
	int32 PayloadSize = 0;
	REQUIRE(FStarhermitVoiceCodecs::ParseFrame(Frame.GetData(), Frame.Num(), Parsed, Payload, PayloadSize));
	CHECK(Parsed.Codec == EStarhermitVoiceCodec::Adpcm16);
	CHECK(Parsed.bMarker);
	CHECK_EQ(Parsed.Sequence, 65535);
	CHECK_EQ(PayloadSize, 164);

	TArray<uint8> Bad = Frame;
	Bad[0] = 1;
	CHECK(!FStarhermitVoiceCodecs::ParseFrame(Bad.GetData(), Bad.Num(), Parsed, Payload, PayloadSize));
	Bad = Frame;
	Bad[4 + 2] = 89; // step index out of range
	CHECK(!FStarhermitVoiceCodecs::ParseFrame(Bad.GetData(), Bad.Num(), Parsed, Payload, PayloadSize));
	Bad = Frame;
	Bad.Pop();
	CHECK(!FStarhermitVoiceCodecs::ParseFrame(Bad.GetData(), Bad.Num(), Parsed, Payload, PayloadSize));
	Bad = Frame;
	Bad[1] = 0x05; // unknown codec
	CHECK(!FStarhermitVoiceCodecs::ParseFrame(Bad.GetData(), Bad.Num(), Parsed, Payload, PayloadSize));
}

TEST(VoiceCodec, PayloadSizesAndRates)
{
	CHECK_EQ(FStarhermitVoiceCodecs::PayloadBytes(EStarhermitVoiceCodec::Pcm16), 640);
	CHECK_EQ(FStarhermitVoiceCodecs::PayloadBytes(EStarhermitVoiceCodec::Ulaw16), 320);
	CHECK_EQ(FStarhermitVoiceCodecs::PayloadBytes(EStarhermitVoiceCodec::Adpcm16), 164);
	CHECK_EQ(FStarhermitVoiceCodecs::PayloadBytes(EStarhermitVoiceCodec::Adpcm8), 84);
	CHECK_EQ(FStarhermitVoiceCodecs::PayloadBytes(static_cast<uint8>(9)), 0);
}

// ---------------------------------------------------------------------------------------------

TEST(Aes256Gcm, Fips197Block)
{
	uint8 Key[32];
	for (int I = 0; I < 32; ++I) Key[I] = static_cast<uint8>(I);
	const std::vector<uint8_t> Plain = FromHex("00112233445566778899aabbccddeeff");
	FStarhermitAes256Gcm Aes(Key);
	uint8 Out[16];
	Aes.EncryptBlock(Plain.data(), Out);
	CHECK(HexOf(Out, 16) == "8ea2b7ca516745bfeafc49904b496089");
}

TEST(Aes256Gcm, NistTestCases13To16)
{
	uint8 Zero[32] = {0};
	FStarhermitAes256Gcm ZeroKey(Zero);
	uint8 Nonce[12] = {0};
	uint8 Tag[16];
	ZeroKey.Seal(Nonce, nullptr, 0, nullptr, 0, nullptr, Tag);
	CHECK(HexOf(Tag, 16) == "530f8afbc74536b9a963b4f1c4cb738b");

	uint8 Block[16] = {0};
	uint8 Cipher[16];
	ZeroKey.Seal(Nonce, nullptr, 0, Block, 16, Cipher, Tag);
	CHECK(HexOf(Cipher, 16) == "cea7403d4d606b6e074ec5d3baf39d18");
	CHECK(HexOf(Tag, 16) == "d0d1c8a799996bf0265b98b5d48ab919");

	const std::vector<uint8_t> Key = FromHex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
	const std::vector<uint8_t> Iv = FromHex("cafebabefacedbaddecaf888");
	const std::vector<uint8_t> Plain = FromHex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
	const std::vector<uint8_t> Aad = FromHex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
	FStarhermitAes256Gcm Aes(Key.data());
	std::vector<uint8_t> Out(Plain.size());
	Aes.Seal(Iv.data(), Aad.data(), static_cast<int32>(Aad.size()), Plain.data(), static_cast<int32>(Plain.size()), Out.data(), Tag);
	CHECK(HexOf(Out.data(), Out.size()) == "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662");
	CHECK(HexOf(Tag, 16) == "76fc6ece0f4e1768cddf8853bb2d551b");

	std::vector<uint8_t> Back(Plain.size());
	CHECK(Aes.Open(Iv.data(), Aad.data(), static_cast<int32>(Aad.size()), Out.data(), static_cast<int32>(Out.size()), Tag, Back.data()));
	CHECK(Back == Plain);
	Tag[0] ^= 1;
	CHECK(!Aes.Open(Iv.data(), Aad.data(), static_cast<int32>(Aad.size()), Out.data(), static_cast<int32>(Out.size()), Tag, Back.data()));
}

TEST(VoiceUdp, DatagramLayoutMatchesAnIndependentImplementation)
{
	// Produced with Python's cryptography AESGCM: key 00..1f, connection id 0102..08, counter 42,
	// direction client->relay, type ping, plaintext "pingping".
	uint8 Key[32];
	for (int I = 0; I < 32; ++I) Key[I] = static_cast<uint8>(I);
	const uint8 Id[8] = {1, 2, 3, 4, 5, 6, 7, 8};
	const uint8 Ping[8] = {'p', 'i', 'n', 'g', 'p', 'i', 'n', 'g'};
	FStarhermitAes256Gcm Aes(Key);
	const TArray<uint8> Datagram = FStarhermitVoiceUdpDatagram::Seal(Aes, FStarhermitVoiceUdpDatagram::ClientPing, Id, 42, FStarhermitVoiceUdpDatagram::ClientToRelay, Ping, 8);
	CHECK(HexOf(Datagram.GetData(), static_cast<size_t>(Datagram.Num())) == "0201020304050607082a000000000000008199b4c90c89e8cfbc30898f688ba11263e6320776a72c3b");
	CHECK_EQ(FStarhermitVoiceUdpDatagram::CounterOf(Datagram.GetData()), 42ULL);
}

TEST(VoiceUdp, SessionOpensRelayDatagramsOnceAndRejectsTampering)
{
	const std::vector<uint8_t> Relay = FromHex("0301020304050607080700000000000000c457c4c59b0074b25c02b68c9272b4ed1ccd7da84435c2f48d3aca57414c63bbe8a24db4");
	uint8 KeyBytes[32];
	for (int I = 0; I < 32; ++I) KeyBytes[I] = static_cast<uint8>(I);
	const uint8 Id[8] = {1, 2, 3, 4, 5, 6, 7, 8};
	TSharedPtr<FStarhermitVoiceUdpSession> Session = FStarhermitVoiceUdpSession::Create(FStarhermitText::Base64Encode(Id, 8), FStarhermitText::Base64Encode(KeyBytes, 32));
	REQUIRE(Session.IsValid());
	FStarhermitVoiceUdpSession::FOpened Opened;
	REQUIRE(Session->Open(Relay.data(), static_cast<int32>(Relay.size()), Opened));
	CHECK_EQ(Opened.Type, FStarhermitVoiceUdpDatagram::RelayAudio);
	CHECK_EQ(Opened.Plaintext.Num(), 20);
	CHECK_EQ(Opened.Plaintext[19], 19);
	// A replay is refused.
	CHECK(!Session->Open(Relay.data(), static_cast<int32>(Relay.size()), Opened));

	std::vector<uint8_t> Tampered = Relay;
	Tampered[20] ^= 1;
	Tampered[9] = 8; // new counter, so only the tag can refuse it
	CHECK(!Session->Open(Tampered.data(), static_cast<int32>(Tampered.size()), Opened));

	std::vector<uint8_t> WrongType = Relay;
	WrongType[0] = FStarhermitVoiceUdpDatagram::ClientAudio;
	CHECK(!Session->Open(WrongType.data(), static_cast<int32>(WrongType.size()), Opened));

	CHECK(!FStarhermitVoiceUdpSession::Create(TEXT("AQID"), FStarhermitText::Base64Encode(KeyBytes, 32)).IsValid());
}

TEST(VoiceUdp, ClientCountersStartAtOneAndIncrease)
{
	uint8 KeyBytes[32] = {0};
	const uint8 Id[8] = {9, 9, 9, 9, 9, 9, 9, 9};
	TSharedPtr<FStarhermitVoiceUdpSession> Session = FStarhermitVoiceUdpSession::Create(FStarhermitText::Base64Encode(Id, 8), FStarhermitText::Base64Encode(KeyBytes, 32));
	REQUIRE(Session.IsValid());
	const uint8 Ping[8] = {0};
	const TArray<uint8> A = Session->SealPing(Ping);
	const TArray<uint8> B = Session->SealAudio(TArray<uint8>{1, 2, 3});
	CHECK_EQ(FStarhermitVoiceUdpDatagram::CounterOf(A.GetData()), 1ULL);
	CHECK_EQ(FStarhermitVoiceUdpDatagram::CounterOf(B.GetData()), 2ULL);
	CHECK_EQ(A[0], FStarhermitVoiceUdpDatagram::ClientPing);
	CHECK_EQ(B[0], FStarhermitVoiceUdpDatagram::ClientAudio);
	CHECK_EQ(B.Num(), FStarhermitVoiceUdpDatagram::Overhead + 3);
}

TEST(VoiceUdp, ReplayWindowSlides)
{
	FStarhermitReplayWindow Window;
	CHECK(!Window.Check(0));
	CHECK(Window.Check(5));
	CHECK(Window.Accept(5));
	CHECK(!Window.Check(5));
	CHECK(Window.Check(3));
	CHECK(!Window.Accept(3));
	CHECK(!Window.Check(3));
	CHECK(Window.Accept(100));
	CHECK(!Window.Check(36)); // 64 behind
	CHECK(Window.Check(37));
	CHECK(Window.Accept(1000));
	CHECK_EQ(Window.GetHighest(), 1000ULL);
}
