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
}
