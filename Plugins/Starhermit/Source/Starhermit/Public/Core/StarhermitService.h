// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"
#include "Core/StarhermitRestClient.h"
#include "Core/StarhermitText.h"
#include "Core/StarhermitTypes.h"

/** Whether a JSON value has the shape a T can be read from. */
template <typename T>
struct TStarhermitJsonShape
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsObject(); }
};

template <typename T>
struct TStarhermitJsonShape<TArray<T>>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsArray(); }
};

template <>
struct TStarhermitJsonShape<FStarhermitJsonValue>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return !Json.IsMissing(); }
};

template <>
struct TStarhermitJsonShape<FString>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsString(); }
};

template <>
struct TStarhermitJsonShape<bool>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsBool(); }
};

template <>
struct TStarhermitJsonShape<int32>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsNumber(); }
};

template <>
struct TStarhermitJsonShape<int64>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsNumber(); }
};

template <>
struct TStarhermitJsonShape<double>
{
	static bool Matches(const FStarhermitJsonValue& Json) { return Json.IsNumber(); }
};

/**
 * Base of every typed service client. A service client only describes endpoints - route, verb,
 * query, body and how to read the answer - and hands the request to the pipeline. It never decides
 * what a 401 means, whether to retry, or how to report a failure.
 */
class STARHERMIT_API FStarhermitServiceBase
{
public:
	explicit FStarhermitServiceBase(TSharedRef<FStarhermitRestClient> InRest) : Rest(MoveTemp(InRest)) {}
	virtual ~FStarhermitServiceBase() = default;

	FStarhermitRestClient& GetRest() const { return *Rest; }
	TSharedRef<FStarhermitRestClient> GetRestRef() const { return Rest; }

protected:
	/**
	 * Sends and reads the body (or its UnwrapMember) as T. A 304 (only possible when the request sent
	 * If-None-Match) succeeds with a default T and Status 304 on the result's info.
	 */
	template <typename T>
	FStarhermitRequestHandle SendModel(FStarhermitRequest Request, TStarhermitCallback<T> OnComplete, const TCHAR* UnwrapMember = nullptr) const
	{
		const FString Member = UnwrapMember ? FString(UnwrapMember) : FString();
		const FString OperationId = Request.OperationId;
		return Rest->Send(MoveTemp(Request), [OnComplete = MoveTemp(OnComplete), Member, OperationId](const TStarhermitResult<FStarhermitApiResponse>& Raw)
		{
			if (!OnComplete) return;
			if (Raw.IsError())
			{
				OnComplete(TStarhermitResult<T>::Failure(Raw.GetError()));
				return;
			}
			const FStarhermitApiResponse& Response = Raw.GetValue();
			if (Response.Status == 304)
			{
				// Only a request that sent If-None-Match accepts a 304: nothing changed, so there is
				// nothing to read. The caller sees Status 304 on the result's info.
				OnComplete(TStarhermitResult<T>::Success(T{}, Response.ToInfo()));
				return;
			}
			FStarhermitJsonValue Json;
			FString ParseError;
			if (!FStarhermitJsonValue::ParseUtf8(Response.Body, Json, &ParseError))
			{
				OnComplete(TStarhermitResult<T>::Failure(SerializationError(OperationId, FString(TEXT("The response was not JSON: ")) + ParseError)));
				return;
			}
			const FStarhermitJsonValue& Source = Member.IsEmpty() ? Json : Json[Member];
			if (!TStarhermitJsonShape<T>::Matches(Source))
			{
				OnComplete(TStarhermitResult<T>::Failure(SerializationError(OperationId,
					Member.IsEmpty() ? FString(TEXT("The response did not have the expected shape.")) : FString(TEXT("The response had no usable '")) + Member + TEXT("' member."))));
				return;
			}
			T Value{};
			StarhermitReadJson(Source, Value);
			OnComplete(TStarhermitResult<T>::Success(MoveTemp(Value), Response.ToInfo()));
		});
	}

	/** Sends and reports success without reading a body (the API's 204, or an empty Ok). */
	FStarhermitRequestHandle SendNoContent(FStarhermitRequest Request, TStarhermitCallback<FStarhermitNoContent> OnComplete) const
	{
		return Rest->Send(MoveTemp(Request), [OnComplete = MoveTemp(OnComplete)](const TStarhermitResult<FStarhermitApiResponse>& Raw)
		{
			if (!OnComplete) return;
			if (Raw.IsError())
				OnComplete(TStarhermitResult<FStarhermitNoContent>::Failure(Raw.GetError()));
			else
				OnComplete(TStarhermitResult<FStarhermitNoContent>::Success(FStarhermitNoContent(), Raw.GetValue().ToInfo()));
		});
	}

	/** Sends and hands back the body as bytes, with its content type, file name and ETag. */
	FStarhermitRequestHandle SendBinary(FStarhermitRequest Request, TStarhermitCallback<FStarhermitBinary> OnComplete) const
	{
		return Rest->Send(MoveTemp(Request), [OnComplete = MoveTemp(OnComplete)](const TStarhermitResult<FStarhermitApiResponse>& Raw)
		{
			if (!OnComplete) return;
			if (Raw.IsError())
			{
				OnComplete(TStarhermitResult<FStarhermitBinary>::Failure(Raw.GetError()));
				return;
			}
			const FStarhermitApiResponse& Response = Raw.GetValue();
			FStarhermitBinary Binary;
			Binary.bNotModified = Response.Status == 304;
			if (!Binary.bNotModified) Binary.Data = Response.Body;
			Binary.ContentType = Response.GetHeader(TEXT("Content-Type"));
			Binary.ETag = Response.GetHeader(TEXT("ETag"));
			Binary.FileName = ReadFileName(Response.GetHeader(TEXT("Content-Disposition")));
			OnComplete(TStarhermitResult<FStarhermitBinary>::Success(MoveTemp(Binary), Response.ToInfo()));
		});
	}

	/** Sends and hands back the parsed JSON untouched, for documents whose shape the game owns. */
	FStarhermitRequestHandle SendJson(FStarhermitRequest Request, TStarhermitCallback<FStarhermitJsonValue> OnComplete, const TCHAR* UnwrapMember = nullptr) const
	{
		return SendModel<FStarhermitJsonValue>(MoveTemp(Request), MoveTemp(OnComplete), UnwrapMember);
	}

	/** Serializes a codec-backed body as JSON. */
	template <typename T>
	static void SetBody(FStarhermitRequest& Request, const T& Body)
	{
		Request.SetJsonBody(StarhermitToJson(Body));
	}

	static FStarhermitError SerializationError(const FString& OperationId, const FString& Message)
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, Message);
		Error.OperationId = OperationId;
		return Error;
	}

	/** filename="x" or filename*=UTF-8''x from Content-Disposition. */
	static FString ReadFileName(const FString& Disposition)
	{
		const int32 Star = Disposition.Find(TEXT("filename*="));
		if (Star != INDEX_NONE)
		{
			FString Value = Disposition.RightChop(Star + 10);
			int32 Semi;
			if (Value.FindChar(';', Semi)) Value = Value.Left(Semi);
			const int32 Quote = Value.Find(TEXT("''"));
			if (Quote != INDEX_NONE) Value = Value.RightChop(Quote + 2);
			return FStarhermitText::UrlDecode(Value.TrimStartAndEnd());
		}
		const int32 Plain = Disposition.Find(TEXT("filename="));
		if (Plain == INDEX_NONE) return FString();
		FString Value = Disposition.RightChop(Plain + 9);
		int32 Semi;
		if (Value.FindChar(';', Semi)) Value = Value.Left(Semi);
		Value = Value.TrimStartAndEnd();
		if (Value.StartsWith(TEXT("\"")) && Value.EndsWith(TEXT("\"")) && Value.Len() >= 2) Value = Value.Mid(1, Value.Len() - 2);
		return Value;
	}

	TSharedRef<FStarhermitRestClient> Rest;
};
