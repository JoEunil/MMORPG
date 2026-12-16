module Net.PacketPool;
import Core.Interface.IPacketPool;
namespace Net {
	void Packet::Release() {
		owner.Return(this);
	}
}