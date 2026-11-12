#include "AnimatorNode.h"

namespace Engine::Graphics::Animation
{
	void AnimatorNode::Archive(Persistence::Archive& a_ar)
	{
		Persistence::ArchiveSection _section(a_ar, "AnimatorNode");

		a_ar.GUIDField("guid", guid);
		a_ar.StringField("name", name);

		a_ar.Field("animID", animID);
		a_ar.Field("speed", speed);
		a_ar.Field("isLoop", isLoop);
		a_ar.Field("additiveWeight", additiveWeight);

		a_ar.Field("editorPos", editorPos);

		size_t _size = outArrows.size();
		if (a_ar.BeginArray("outArrows", _size))
		{
			if (a_ar.IsLoading()) outArrows.resize(_size);

			for (size_t _i = 0; _i < _size; ++_i)
			{
				if (a_ar.BeginObject(_i))
				{
					outArrows[_i].Archive(a_ar);
					a_ar.EndObject();
				}
			}
			a_ar.EndArray();
		}
		else if (a_ar.IsLoading())
		{
			outArrows.clear();
		}

		if (a_ar.IsLoading())
		{
			nameHash = Core::String::ToHash(name);
		}
	}
}
