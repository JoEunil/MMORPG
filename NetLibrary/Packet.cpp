module Net.PacketPool;
import Core.Interface.IPacket;
import Core.Interface.IPacketPool;
namespace Net {
	void Packet::Release() {
		if (owner)
			owner->Return(this);
	}
}