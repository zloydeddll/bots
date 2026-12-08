// what gesture a player shows right now (the server knows it too): a raised hand (F1, the greeting) or
// hands up (surrender) makes the bots hold their fire
modded class EmoteManager
{
	int Bots_Gesture()
	{
		if (m_Player && m_Player.IsSurrendered())
			return EmoteConstants.ID_EMOTE_SURRENDER;
		if (!m_bEmoteIsPlaying)
			return 0;
		return m_CurrentGestureID;
	}

	// a bot sitting at the camp fire: up at once (a fight)
	void Bots_StopEmote()
	{
		if (m_Callback && m_bEmoteIsPlaying)
			m_Callback.InternalCommand(DayZPlayerConstants.CMD_ACTIONINT_INTERRUPT);
	}

	bool Bots_Playing()
	{
		return m_bEmoteIsPlaying;
	}
}
