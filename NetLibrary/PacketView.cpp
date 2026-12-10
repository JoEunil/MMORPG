module Net.ClientContext.PacketView;

namespace Net {
	void PacketView:: Release() {
		if (owner)
			owner->ReleaseBuffer(this);
	}
}
