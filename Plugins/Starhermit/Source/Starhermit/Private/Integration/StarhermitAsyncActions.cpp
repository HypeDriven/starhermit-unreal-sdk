// Copyright (c) 2026 Starhermit. MIT License.
#include "Integration/StarhermitAsyncActions.h"

#include "Core/StarhermitText.h"
#include "Integration/StarhermitSubsystem.h"
#include "StarhermitClient.h"

namespace
{
	template <typename TAction>
	TAction* MakeAction(UObject* WorldContextObject)
	{
		TAction* Action = NewObject<TAction>();
		Action->RegisterWithGameInstance(WorldContextObject);
		return Action;
	}
}

void UStarhermitAsyncAction::Activate()
{
	UStarhermitSubsystem* Subsystem = UStarhermitSubsystem::Get(WorldContext.Get());
	const TSharedPtr<FStarhermitClient> Client = Subsystem ? Subsystem->GetClient() : nullptr;
	if (!Client.IsValid())
	{
		Fail(FStarhermitError::FeatureUnavailable(TEXT("blueprint"), FStarhermitFeatureReasons::AdapterNotConfigured,
			TEXT("Starhermit is not configured for this game instance (see Project Settings > Plugins > Starhermit).")));
		return;
	}
	Start(*Client);
}

void UStarhermitAsyncAction::Cancel()
{
	Handle.Cancel();
}

void UStarhermitAsyncAction::Fail(const FStarhermitError& Error)
{
	OnFailure.Broadcast(Error);
	Finish();
}

void UStarhermitAsyncAction::Finish()
{
	SetReadyToDestroy();
}

// Each node: capture a weak pointer to itself, so a node destroyed with its game instance is never
// called into, and finish exactly once.
#define STARHERMIT_ACTION_CALLBACK(ResultType, OnOk)                                         \
	[WeakThis = TWeakObjectPtr<ThisClass>(this)](const TStarhermitResult<ResultType>& Result) \
	{                                                                                        \
		ThisClass* Self = WeakThis.Get();                                                    \
		if (!Self) return;                                                                   \
		if (Result.IsError())                                                                \
		{                                                                                    \
			Self->Fail(Result.GetError());                                                   \
			return;                                                                          \
		}                                                                                    \
		OnOk;                                                                                \
		Self->Finish();                                                                      \
	}

// -----------------------------------------------------------------------------------------------

UStarhermitGetProfileAction* UStarhermitGetProfileAction::GetMyProfile(UObject* WorldContextObject)
{
	UStarhermitGetProfileAction* Action = MakeAction<UStarhermitGetProfileAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	return Action;
}

bool UStarhermitGetProfileAction::Start(FStarhermitClient& Client)
{
	Handle = Client.Me().GetProfile(STARHERMIT_ACTION_CALLBACK(FStarhermitAccountProfile, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitGetGameInfoAction* UStarhermitGetGameInfoAction::GetGameInfo(UObject* WorldContextObject, const FString& Slug)
{
	UStarhermitGetGameInfoAction* Action = MakeAction<UStarhermitGetGameInfoAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->Slug = Slug;
	return Action;
}

bool UStarhermitGetGameInfoAction::Start(FStarhermitClient& Client)
{
	const FString Game = Slug.IsEmpty() ? Client.GetOptions().GameSlug : Slug;
	Handle = Client.Game(Game).GetInfo(STARHERMIT_ACTION_CALLBACK(FStarhermitGameInfo, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitMintLaunchTokenAction* UStarhermitMintLaunchTokenAction::MintLaunchToken(UObject* WorldContextObject, const FString& Slug)
{
	UStarhermitMintLaunchTokenAction* Action = MakeAction<UStarhermitMintLaunchTokenAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->Slug = Slug;
	return Action;
}

bool UStarhermitMintLaunchTokenAction::Start(FStarhermitClient& Client)
{
	const FString Game = Slug.IsEmpty() ? Client.GetOptions().GameSlug : Slug;
	Handle = Client.Game(Game).MintLaunchToken(STARHERMIT_ACTION_CALLBACK(FStarhermitGameLaunchToken, Self->OnSuccess.Broadcast()));
	return true;
}

UStarhermitSubmitScoreAction* UStarhermitSubmitScoreAction::SubmitLeaderboardScore(UObject* WorldContextObject, const FString& LeaderboardId, double Score)
{
	UStarhermitSubmitScoreAction* Action = MakeAction<UStarhermitSubmitScoreAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->LeaderboardId = LeaderboardId;
	Action->Score = Score;
	return Action;
}

bool UStarhermitSubmitScoreAction::Start(FStarhermitClient& Client)
{
	FStarhermitLeaderboardScoreSubmission Body;
	Body.Score = Score;
	Handle = Client.Leaderboards().SubmitScore(LeaderboardId, Body, STARHERMIT_ACTION_CALLBACK(FStarhermitLeaderboardEntry, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitGetLeaderboardEntriesAction* UStarhermitGetLeaderboardEntriesAction::GetLeaderboardEntries(UObject* WorldContextObject, const FString& LeaderboardId, int32 Page, int32 PageSize, bool bFriendsOnly)
{
	UStarhermitGetLeaderboardEntriesAction* Action = MakeAction<UStarhermitGetLeaderboardEntriesAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->LeaderboardId = LeaderboardId;
	Action->Page = Page;
	Action->PageSize = PageSize;
	Action->bFriendsOnly = bFriendsOnly;
	return Action;
}

bool UStarhermitGetLeaderboardEntriesAction::Start(FStarhermitClient& Client)
{
	FStarhermitLeaderboardsGetEntriesParams Params;
	Params.Page = Page;
	Params.PageSize = PageSize;
	if (bFriendsOnly) Params.bFriendsOnly = true;
	Handle = Client.Leaderboards().GetEntries(LeaderboardId, Params, STARHERMIT_ACTION_CALLBACK(FStarhermitLeaderboardEntryPage, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitUnlockAchievementAction* UStarhermitUnlockAchievementAction::UnlockAchievement(UObject* WorldContextObject, const FString& AchievementDefinitionId)
{
	UStarhermitUnlockAchievementAction* Action = MakeAction<UStarhermitUnlockAchievementAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->AchievementDefinitionId = AchievementDefinitionId;
	return Action;
}

bool UStarhermitUnlockAchievementAction::Start(FStarhermitClient& Client)
{
	FStarhermitAchievementUnlockRequest Body;
	Body.AchievementDefinitionId = AchievementDefinitionId;
	Handle = Client.Achievements().Unlock(Body, STARHERMIT_ACTION_CALLBACK(FStarhermitNoContent, Self->OnSuccess.Broadcast()));
	return true;
}

UStarhermitGetFriendsAction* UStarhermitGetFriendsAction::GetFriends(UObject* WorldContextObject)
{
	UStarhermitGetFriendsAction* Action = MakeAction<UStarhermitGetFriendsAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	return Action;
}

bool UStarhermitGetFriendsAction::Start(FStarhermitClient& Client)
{
	Handle = Client.Friends().GetFriends(STARHERMIT_ACTION_CALLBACK(TArray<FStarhermitFriend>, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitDownloadCloudSaveAction* UStarhermitDownloadCloudSaveAction::DownloadCloudSave(UObject* WorldContextObject, const FString& GameKey, const FString& IfNoneMatch)
{
	UStarhermitDownloadCloudSaveAction* Action = MakeAction<UStarhermitDownloadCloudSaveAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->GameKey = GameKey;
	Action->IfNoneMatch = IfNoneMatch;
	return Action;
}

bool UStarhermitDownloadCloudSaveAction::Start(FStarhermitClient& Client)
{
	FStarhermitCloudSavesDownloadParams Params;
	if (!IfNoneMatch.IsEmpty()) Params.IfNoneMatch = IfNoneMatch;
	Handle = Client.CloudSaves().Download(GameKey, Params, STARHERMIT_ACTION_CALLBACK(FStarhermitBinary, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitUploadCloudSaveAction* UStarhermitUploadCloudSaveAction::UploadCloudSave(UObject* WorldContextObject, const FString& GameKey, const TArray<uint8>& Data, const FString& IfMatch)
{
	UStarhermitUploadCloudSaveAction* Action = MakeAction<UStarhermitUploadCloudSaveAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	Action->GameKey = GameKey;
	Action->Data = Data;
	Action->IfMatch = IfMatch;
	return Action;
}

bool UStarhermitUploadCloudSaveAction::Start(FStarhermitClient& Client)
{
	FStarhermitCloudSaveUpload Body;
	Body.DataBase64 = FStarhermitText::Base64Encode(Data);
	FStarhermitCloudSavesUploadParams Params;
	if (!IfMatch.IsEmpty()) Params.IfMatch = IfMatch;
	Handle = Client.CloudSaves().Upload(GameKey, Body, Params, STARHERMIT_ACTION_CALLBACK(FStarhermitCloudSaveVersion, Self->OnSuccess.Broadcast(Result.GetValue())));
	return true;
}

UStarhermitSynchronizeClockAction* UStarhermitSynchronizeClockAction::SynchronizeServerClock(UObject* WorldContextObject)
{
	UStarhermitSynchronizeClockAction* Action = MakeAction<UStarhermitSynchronizeClockAction>(WorldContextObject);
	Action->WorldContext = WorldContextObject;
	return Action;
}

bool UStarhermitSynchronizeClockAction::Start(FStarhermitClient& Client)
{
	Client.SynchronizeClock(STARHERMIT_ACTION_CALLBACK(FStarhermitServerClock, Self->OnSuccess.Broadcast()));
	return true;
}

#undef STARHERMIT_ACTION_CALLBACK
