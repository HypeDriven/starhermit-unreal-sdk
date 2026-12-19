// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitTypes.h"
#include "Generated/StarhermitModels.h"
#include "Kismet/BlueprintAsyncActionBase.h"

#include "StarhermitAsyncActions.generated.h"

/**
 * Blueprint latent nodes for the operations a Blueprint-driven game reaches for most. Each node
 * calls back exactly once, on OnSuccess or OnFailure. Everything else is available from C++ through
 * UStarhermitSubsystem::GetClient(), which exposes the whole typed API.
 */

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitFailed, const FStarhermitError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnStarhermitDone);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitProfile, const FStarhermitAccountProfile&, Profile);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitGameInfo, const FStarhermitGameInfo&, Game);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitLeaderboardEntry, const FStarhermitLeaderboardEntry&, Entry);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitLeaderboardPage, const FStarhermitLeaderboardEntryPage&, Page);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitFriends, const TArray<FStarhermitFriend>&, Friends);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitBinary, const FStarhermitBinary&, Data);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStarhermitCloudSaveVersion, const FStarhermitCloudSaveVersion&, Version);

/** Shared plumbing: failure output, cancellation, keeping the node alive while it runs. */
UCLASS(Abstract)
class STARHERMIT_API UStarhermitAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Fired with the error when the operation fails (cancellation included). */
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitFailed OnFailure;

	/** Cancels the operation; OnFailure then fires with a Cancelled error. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit")
	void Cancel();

	virtual void Activate() override;

protected:
	/** Starts the operation; return false (after calling Fail) when it cannot start. */
	virtual bool Start(class FStarhermitClient& Client) PURE_VIRTUAL(UStarhermitAsyncAction::Start, return false;);

	void Fail(const FStarhermitError& Error);
	void Finish();

	TWeakObjectPtr<UObject> WorldContext;
	FStarhermitRequestHandle Handle;
};

UCLASS()
class STARHERMIT_API UStarhermitGetProfileAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitProfile OnSuccess;

	/** Reads the signed-in account's profile. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Account", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitGetProfileAction* GetMyProfile(UObject* WorldContextObject);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
};

UCLASS()
class STARHERMIT_API UStarhermitGetGameInfoAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitGameInfo OnSuccess;

	/** Reads a game's metadata and the caller's standing in it. Empty Slug uses the project's game. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Games", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitGetGameInfoAction* GetGameInfo(UObject* WorldContextObject, const FString& Slug);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString Slug;
};

UCLASS()
class STARHERMIT_API UStarhermitMintLaunchTokenAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	/** The token is stored for launch-scoped calls; it is never handed to Blueprints. */
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitDone OnSuccess;

	/** Mints and stores a launch token for a game. Empty Slug uses the project's game. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Games", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitMintLaunchTokenAction* MintLaunchToken(UObject* WorldContextObject, const FString& Slug);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString Slug;
};

UCLASS()
class STARHERMIT_API UStarhermitSubmitScoreAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitLeaderboardEntry OnSuccess;

	/** Retired by the platform: always fails with 410. Scores are written only by a game's server logic. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Leaderboards", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DeprecatedFunction, DeprecationMessage = "The platform no longer accepts scores from clients; submit them from the game's server logic."))
	static UStarhermitSubmitScoreAction* SubmitLeaderboardScore(UObject* WorldContextObject, const FString& LeaderboardId, double Score);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString LeaderboardId;
	double Score = 0;
};

UCLASS()
class STARHERMIT_API UStarhermitGetLeaderboardEntriesAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitLeaderboardPage OnSuccess;

	/** One page of a leaderboard, ranked by the server. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Leaderboards", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitGetLeaderboardEntriesAction* GetLeaderboardEntries(UObject* WorldContextObject, const FString& LeaderboardId, int32 Page = 1, int32 PageSize = 20, bool bFriendsOnly = false);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString LeaderboardId;
	int32 Page = 1;
	int32 PageSize = 20;
	bool bFriendsOnly = false;
};

UCLASS()
class STARHERMIT_API UStarhermitUnlockAchievementAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitDone OnSuccess;

	/** Unlocks a client-claimable achievement for the signed-in account. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Achievements", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitUnlockAchievementAction* UnlockAchievement(UObject* WorldContextObject, const FString& AchievementDefinitionId);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString AchievementDefinitionId;
};

UCLASS()
class STARHERMIT_API UStarhermitGetFriendsAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitFriends OnSuccess;

	/** The friends list, with the presence each friend lets the caller see. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Social", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitGetFriendsAction* GetFriends(UObject* WorldContextObject);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
};

UCLASS()
class STARHERMIT_API UStarhermitDownloadCloudSaveAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	/** The archive and its version (ETag); bNotModified when IfNoneMatch matched. */
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitBinary OnSuccess;

	/** Downloads a cloud save. Pass the ETag you hold as IfNoneMatch to skip an unchanged download. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Cloud Saves", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitDownloadCloudSaveAction* DownloadCloudSave(UObject* WorldContextObject, const FString& GameKey, const FString& IfNoneMatch);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString GameKey;
	FString IfNoneMatch;
};

UCLASS()
class STARHERMIT_API UStarhermitUploadCloudSaveAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitCloudSaveVersion OnSuccess;

	/**
	 * Uploads a cloud save. IfMatch (the version you compared against) makes the write conditional: a
	 * write that lost to another device fails with 412 rather than overwriting it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Cloud Saves", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitUploadCloudSaveAction* UploadCloudSave(UObject* WorldContextObject, const FString& GameKey, const TArray<uint8>& Data, const FString& IfMatch);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
	FString GameKey;
	TArray<uint8> Data;
	FString IfMatch;
};

UCLASS()
class STARHERMIT_API UStarhermitSynchronizeClockAction : public UStarhermitAsyncAction
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable)
	FOnStarhermitDone OnSuccess;

	/** Measures the server clock's offset; read it from the client afterwards. */
	UFUNCTION(BlueprintCallable, Category = "Starhermit|Time", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UStarhermitSynchronizeClockAction* SynchronizeServerClock(UObject* WorldContextObject);

protected:
	virtual bool Start(FStarhermitClient& Client) override;
};
