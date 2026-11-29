using ClientCore.PacketHelper;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using static ClientCore.Config;
using static ClientCore.PacketHelper.Packet;

namespace ClientCore.PacketHelper
{
    public static class DeltaControlFields
    {
        public const ushort Add = 0xFF00;
        public const ushort Remove = 0xFF01;
        public const ushort CharacterProfileId = 10;
        public const ushort MonsterMaxHp = 4;
        public const ushort MonsterAttacked = 5;
        public const ushort MonsterType = 6;
    }

    internal enum OP_CODE
    {
        AUTH = 1,
        AUTH_RESPONSE = 2,
        CHARACTER_LIST = 3,
        CHARACTER_LIST_RESPONSE = 4,
        ENTER_WORLD = 5,
        ENTER_WORLD_RESPONSE = 6,

        ZONE_FULL_STATE_BROADCAST = 7,
        ZONE_DELTA_UPDATE_BROADCAST = 8,
        MONSTER_FULL_STATE_BROADCAST = 9,
        MONSTER_DELTA_UPDATE_BROADCAST = 10,

        ACTION = 11,                 // 이동 + 공격 + 스킬 사용 등 행동 패킷
        ACTION_RESULT = 12,
        CHAT = 13,
        CHAT_WHISPER = 14,
        CHAT_BROADCAST = 15,

        ZONE_CHANGE = 16,
        ZONE_CHANGE_RESPONSE = 17,

        INVENTORY_UPDATE = 18,
        INVENTORY_UPDATE_RES = 19,
        INVENTORY_REQ = 20,
        INVENTORY_RES = 21,
        PING = 22, // 서버 송신
        PONG = 23, // 클라이언트 송신
        PROFILE_BATCH = 24,
        PROFILE_BATCH_RES = 25,
        BAZAAR_SEARCH = 26,
        BAZAAR_SEARCH_RES = 27,
        BAZAAR_MY_LIST = 28,
        BAZAAR_MY_LIST_RES = 29,
        BAZAAR_CLAIM = 30,
        BAZAAR_CLAIM_RES = 31,
        BAZAAR_BUY = 32,
        BAZAAR_BUY_RES = 33,
        BAZAAR_CHECK_OUTBOX = 34,
        BAZAAR_CHECK_OUTBOX_RES = 35,
        BAZAAR_CANCEL_LISTING = 36,
        BAZAAR_CANCEL_LISTING_RES = 37,
        ZONE_RESYNC = 38,
        RESPAWN_TO_TOWN = 39,
        BAZAAR_REGISTER = 40,
        BAZAAR_REGISTER_RES = 41,
        WALLET_REQUEST = 42,
        WALLET_GOLD_RES = 43,
        WALLET_DIAMOND_RES = 44,
        ITEM_USE = 45,
        ITEM_USE_RES = 46,
        ITEM_REWARD = 47,
        PARRY = 48,
        PARRY_RES = 49,
        GOLD_REWARD = 50,
        BAZAAR_OUTBOX_LIST = 51,
        BAZAAR_OUTBOX_LIST_RES = 52,
        EQUIPMENT_GET = 53,
        EQUIPMENT_SET = 54,
        EQUIPMENT_RES = 55,
    }
    
    public enum ZoneChangeStatus : byte { Failed, Field, Lobby }

    public enum ZONE_CHANGE : byte
    {
        ENTER = 0,
        UP = 1,
        DOWN = 2,
        LEFT = 3,
        RIGHT = 4
    }
    public enum CHAT_SCOPE : byte
    {
        Global = 0,
        Zone = 1,
        Whisper = 2,
    };

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct PacketHeader
    {
        public ushort magic;
        public uint length;
        public byte opcode;
        public byte flags;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    internal struct AuthRequestBody
    {
        public ulong userID;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 37)]
        public byte[] sessionToken;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct AuthResponseBody
    {
        public byte resStatus;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct CharacterInfo
    {
        public ulong characterID;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_CHARNAME_LEN)]
        public byte[] name;

        public ushort level;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct CharacterListResponseBody
    {
        public byte resStatus;
        public byte count;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_CHARACTER)]
        public CharacterInfo[] characters;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct EnterWorldRequestBody
    {
        public ulong characterID;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct EnterWorldResponseBody
    {
        public byte resStatus;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_CHARNAME_LEN)]
        public byte[] name;

        public ushort attack;
        public ushort level;
        public uint exp;
        public int hp;
        public int mp;
        public int maxHp;
        public int maxMp;
        public byte dir;
        public float startX;
        public float startY;
        public ushort currentZone;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct InventoryUpdateBody
    {
        public uint itemID;
        public byte op;
        public short change;
        public byte slot;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct InventoryItem
    {
        public uint itemID;
        public ushort quantity;
        public byte slot;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct InventoryResBody
    {
        public byte resStatus;
        public ushort itemCount;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_INVENTORY_ITEMS)]
        public InventoryItem[] items;
    }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct BazaarOutboxItem
    {
        public ulong eventID, listingID;
        public uint itemID, quantity;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct BazaarListing
    {
        public ulong listingID;
        public ulong sellerCharacterID;
        public uint itemID;
        public ushort quantity;
        public ulong price;
        public ulong registeredAt;
        public byte status;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct BazaarRegisterRequestBody
    {
        public uint requestID;
        public byte inventorySlot;
        public ushort quantity;
        public ulong totalDiamondPrice;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct BazaarRegisterResponseBody { public uint requestID; public byte resStatus; }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct WalletRequestBody { public uint requestID; }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct WalletGoldResponseBody { public uint requestID; public byte resStatus; public ulong gold; }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct WalletDiamondResponseBody { public uint requestID; public byte resStatus; public ulong diamond; }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ZoneChangeBody
    {
        public byte op;
    }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ZoneResyncBody { public ulong ownershipEpoch; }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct RespawnToTownBody { public ulong ownershipEpoch; }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ZoneChangeResponseBody
    {
        public byte resStatus;
        public ushort zoneID;
        public ulong chatID;
        public uint zoneInternalID;
        public float startX;
        public float startY;
        public ulong zoneGeneration;
        public ulong ownershipEpoch;
    }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ChatRequestBody
    {
        public CHAT_SCOPE scope;
        public ushort messageLength;
        public ulong targetChatID;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ChatWhisperBody
    {
        public ushort messageLen;
        public ulong senderChatID;
        public uint senderProfileId;
    };// + raw char*

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ChatEntity
    {
        public ulong senderChatID; // sender
        public ushort offset;
        public ushort messageLength;
        public uint senderProfileId;
    };

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ChatBatchNotifyBody
    {
        public ushort chatCnt;
        public ushort totalMessageLength;
        public CHAT_SCOPE scope;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_CHAT_PACKET)]
        public ChatEntity[] entities;
    };

    public struct ProfileEntry
    {
        public uint profileId;
        public uint version;
        public string name;
    }


    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ActionRequestBody
    {
        public byte dir;      // 애니메이션/스킬 시전 방향
        public float x, y;    // 이동 후 최종 좌표(절대). 서버가 경과 시간 대비 이동량을 검증한다.
        public byte skillSlot;
        public ulong ownershipEpoch;
        public float aimAngle;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ActionResultField
    {
        public byte casterType;
        public uint casterId;
        public byte skillSlot;
        public byte dir;
        public float x, y;
        public uint skillId;
        public ushort skillPhase;
        public float aimAngle;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct ActionResultBody
    {
        public ushort count;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = ACTION_RESULT_COUNT)]
        public ActionResultField[] actions;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct DeltaUpdateField
    {
        public uint zoneInternalID;
        public ushort fieldID;
        public uint fieldVal;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct DeltaSnapshotBody
    {
        public ushort count;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = DELTA_UPDATE_COUNT)]
        public DeltaUpdateField[] updates;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct FullStateField
    {
        public uint zoneInternalID;
        public uint profileId;
        public uint profileVersion;
        public int hp;
        public int mp;
        public int maxHp;
        public int maxMp;
        public uint exp;
        public ushort level;
        public byte dir;
        public float x;
        public float y;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct FullSnapshotBody
    {
        public ushort count;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_ZONE_CAPACITY)]
        public FullStateField[] states;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct MonsterDeltaField
    {
        public ushort internalId;
        public ushort fieldId;
        public uint fieldVal;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct MonsterDeltaSnapshotBody
    {
        public ushort count;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_MONSTER_DELTA)]
        public MonsterDeltaField[] updates;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct MonsterFullField
    {
        public ushort internalId;
        public int hp;
        public int maxHp;
        public uint attacked;
        public float x;
        public float y;
        public byte dir;
        public ushort monsterId;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct MonsterFullSnapshotBody
    {
        public ushort count;

        [MarshalAs(UnmanagedType.ByValArray, SizeConst = MAX_MONSTER_COUNT)]
        public MonsterFullField[] states;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct Ping
    {
        public ulong serverTimeMs;
        public ulong rtt;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct Pong
    {
        public ulong serverTimeMs;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct STPacket<T> where T : struct
    {
        public PacketHeader header;
        public T body;
    }
    public class Packet
    {
        public const byte PARRY_SKILL_SLOT = 254;
        public const uint PARRY_SKILL_ID = uint.MaxValue;
        public const byte PARRY_TIMEOUT_STATUS = byte.MaxValue; // Local callback only; never accepted from the wire.
        private static readonly UTF8Encoding StrictUtf8 = new UTF8Encoding(false, true);
        
        private static T ByteArrayToStructure<T>(byte[] bytes) where T : struct
        {
            GCHandle handle = GCHandle.Alloc(bytes, GCHandleType.Pinned);
            // 객체가 GarbageCollector에 의해 이동되지 않도록 고정 -> 포인터 처럼 사용 가능해짐
            try
            {
                return Marshal.PtrToStructure<T>(handle.AddrOfPinnedObject());
            }
            finally
            {
                handle.Free();
            }
        }
        internal static byte[] Serialize<T>(STPacket<T> packet) where T : struct
        {
            int headerSize = Marshal.SizeOf<PacketHeader>();
            int bodySize = Marshal.SizeOf<T>();
            int totalSize = headerSize + bodySize;

            byte[] arr = new byte[totalSize];
            packet.header.length = (uint)totalSize;

            IntPtr ptr = Marshal.AllocHGlobal(totalSize);

            try
            {
                Marshal.StructureToPtr(packet.header, ptr, false);
                Marshal.Copy(ptr, arr, 0, headerSize);

                IntPtr bodyPtr = IntPtr.Add(ptr, headerSize);
                Marshal.StructureToPtr(packet.body, bodyPtr, false);
                Marshal.Copy(bodyPtr, arr, headerSize, bodySize);
                // generic 타입의 인스턴스를 StructureToPtr로 넘기면 에러 발생
                // packet.body는 보내는 시점에 해당 body 타입의 인스턴스임
            }
            finally
            {
                Marshal.FreeHGlobal(ptr);
            }

            return arr;
        }
        internal static byte[] SerializeHeaderOnly(PacketHeader header)
        {
            int headerSize = Marshal.SizeOf<PacketHeader>();
            byte[] arr = new byte[headerSize];

            header.length = (uint)headerSize;

            IntPtr ptr = Marshal.AllocHGlobal(headerSize);
            try
            {
                Marshal.StructureToPtr(header, ptr, false);
                Marshal.Copy(ptr, arr, 0, headerSize);
            }
            finally
            {
                Marshal.FreeHGlobal(ptr);
            }

            return arr;
        }

        internal static byte[] SerializeChatPacket(PacketHeader header, ChatRequestBody body, string message, byte scope, ulong targetID)
        {
            if (string.IsNullOrWhiteSpace(message) || message.IndexOfAny(new[] { '\0', '\r', '\n' }) >= 0)
                throw new ArgumentException("Enter a single-line chat message.");
            if (scope > (byte)CHAT_SCOPE.Whisper || (scope != (byte)CHAT_SCOPE.Whisper && targetID != 0))
                throw new ArgumentException("Invalid chat destination.");
            byte[] messageBytes = StrictUtf8.GetBytes(message);
            if (messageBytes.Length > 128) throw new ArgumentException("Chat message exceeds 128 UTF8 bytes.");

            int bodySize = Marshal.SizeOf<ChatRequestBody>();
            // 전체 패킷 사이즈
            int totalSize = Marshal.SizeOf<PacketHeader>() + bodySize + messageBytes.Length;
            header.length = (uint)totalSize;
            body.messageLength = (ushort)messageBytes.Length;
            body.scope = (CHAT_SCOPE)scope;
            body.targetChatID = targetID;

            byte[] bodyBytes = new byte[bodySize];

            //body 직렬화
            IntPtr ptr = Marshal.AllocHGlobal(bodySize);
            try
            {
                Marshal.StructureToPtr(body, ptr, false);
                Marshal.Copy(ptr, bodyBytes, 0, bodySize);
            }
            finally
            {
                Marshal.FreeHGlobal(ptr);
            }

            byte[] result = new byte[totalSize];

            // header 복사
            IntPtr headerPtr = Marshal.AllocHGlobal(Marshal.SizeOf<PacketHeader>());
            try
            {
                Marshal.StructureToPtr(header, headerPtr, false);
                Marshal.Copy(headerPtr, result, 0, Marshal.SizeOf<PacketHeader>());
            }
            finally
            {
                Marshal.FreeHGlobal(headerPtr);
            }

            // body + message 복사
            Buffer.BlockCopy(bodyBytes, 0, result, Marshal.SizeOf<PacketHeader>(), bodySize);
            Buffer.BlockCopy(messageBytes, 0, result, Marshal.SizeOf<PacketHeader>() + bodySize, messageBytes.Length);

            return result;
        }
        public static PacketHeader ExtractHeader(byte[] arr)
        {
            if (arr.Length < Marshal.SizeOf<PacketHeader>())
                throw new ArgumentException("Byte array is too small for packet header");

            int headerSize = Marshal.SizeOf<PacketHeader>();
            IntPtr headerPtr = Marshal.AllocHGlobal(headerSize);

            try
            {
                Marshal.Copy(arr, 0, headerPtr, headerSize);
                return Marshal.PtrToStructure<PacketHeader>(headerPtr);
            }
            finally
            {
                Marshal.FreeHGlobal(headerPtr);
            }
        }
        public struct Message 
        {
            public byte scope;
            public ulong senderID;
            public uint senderProfileId;
            public string message;
        }

        internal static Message DeserializeChatWhisper(PacketHeader header, byte[] buffer)
        {
            ValidateChatProfileFrame(header, buffer, 14, 22);
            ushort length = BitConverter.ToUInt16(buffer, 8);
            if (22 + length != buffer.Length) throw new ArgumentException("Invalid whisper length.");
            return new Message
            {
                scope = (byte)CHAT_SCOPE.Whisper,
                senderID = BitConverter.ToUInt64(buffer, 10),
                senderProfileId = BitConverter.ToUInt32(buffer, 18),
                message = StrictUtf8.GetString(buffer, 22, length)
            };
        }
        internal static  Message[] DeserializeChatBatch(PacketHeader header, byte[] buffer)
        {
            // Ten fixed 16-byte entity slots precede the variable message region.
            ValidateChatProfileFrame(header, buffer, 15, 173);
            ushort count = BitConverter.ToUInt16(buffer, 8);
            ushort total = BitConverter.ToUInt16(buffer, 10);
            byte scope = buffer[12];
            if (count > 10 || scope > (byte)CHAT_SCOPE.Whisper || 173 + total != buffer.Length)
                throw new ArgumentException("Invalid chat count, scope or payload length.");
            var messages = new Message[count];
            for (int i = 0; i < count; i++)
            {
                int entity = 13 + i * 16;
                ushort offset = BitConverter.ToUInt16(buffer, entity + 8);
                ushort length = BitConverter.ToUInt16(buffer, entity + 10);
                if ((int)offset + length > total) throw new ArgumentException("Invalid chat message range.");
                messages[i] = new Message
                {
                    scope = scope,
                    senderID = BitConverter.ToUInt64(buffer, entity),
                    senderProfileId = BitConverter.ToUInt32(buffer, entity + 12),
                    message = StrictUtf8.GetString(buffer, 173 + offset, length)
                };
            }
            return messages;
        }

        private static void ValidateChatProfileFrame(PacketHeader header, byte[] buffer, byte opcode, int minimum)
        {
            if (buffer == null || buffer.Length < minimum || header.magic != MAGIC ||
                header.length != buffer.Length || header.opcode != opcode || header.flags != 0)
                throw new ArgumentException("Invalid chat/profile frame.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length ||
                actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched packet header.");
        }

        internal static ProfileEntry[] DeserializeProfiles(PacketHeader header, byte[] buffer)
        {
            ValidateChatProfileFrame(header, buffer, 25, 10);
            ushort count = BitConverter.ToUInt16(buffer, 8);
            if (count > 50 || 10 + count * 40 != buffer.Length)
                throw new ArgumentException("Invalid profile count or length.");
            var result = new ProfileEntry[count];
            var ids = new HashSet<uint>();
            for (int i = 0; i < count; i++)
            {
                int offset = 10 + i * 40;
                uint id = BitConverter.ToUInt32(buffer, offset);
                if (id == 0 || !ids.Add(id)) throw new ArgumentException("Invalid or duplicate profile ID.");
                int length = Array.IndexOf(buffer, (byte)0, offset + 8, 32) - (offset + 8);
                if (length < 0) throw new ArgumentException("Unterminated profile name.");
                result[i] = new ProfileEntry
                {
                    profileId = id,
                    version = BitConverter.ToUInt32(buffer, offset + 4),
                    name = StrictUtf8.GetString(buffer, offset + 8, length)
                };
            }
            return result;
        }

        internal static InventoryResBody DeserializeInventory(PacketHeader header, byte[] buffer)
        {
            ValidateChatProfileFrame(header, buffer, 21, 81);
            if (buffer.Length != 81 || buffer[8] > 1)
                throw new ArgumentException("Invalid inventory frame.");
            ushort count = BitConverter.ToUInt16(buffer, 9);
            if (count > 10 || (buffer[8] == 0 && count != 0))
                throw new ArgumentException("Invalid inventory count.");
            var items = new InventoryItem[count];
            var slots = new HashSet<byte>();
            for (int i = 0; i < count; i++)
            {
                int offset = 11 + 7 * i;
                var item = new InventoryItem { itemID = BitConverter.ToUInt32(buffer, offset),
                    quantity = BitConverter.ToUInt16(buffer, offset + 4), slot = buffer[offset + 6] };
                if (item.itemID == 0 || item.quantity == 0 || item.slot >= 10 || !slots.Add(item.slot))
                    throw new ArgumentException("Invalid inventory row.");
                items[i] = item;
            }
            return new InventoryResBody { resStatus = buffer[8], itemCount = count, items = items };
        }

        internal static byte[] SerializeProfileRequest(uint[] profileIds)
        {
            if (profileIds == null || profileIds.Length == 0 || profileIds.Length > 50)
                throw new ArgumentException("Invalid profile request count.");
            var ids = new HashSet<uint>();
            var result = new byte[10 + profileIds.Length * 4];
            Buffer.BlockCopy(SerializeHeaderOnly(new PacketHeader { magic = MAGIC, opcode = (byte)OP_CODE.PROFILE_BATCH }), 0, result, 0, 8);
            Buffer.BlockCopy(BitConverter.GetBytes((uint)result.Length), 0, result, 2, 4);
            Buffer.BlockCopy(BitConverter.GetBytes((ushort)profileIds.Length), 0, result, 8, 2);
            for (int i = 0; i < profileIds.Length; i++)
            {
                if (profileIds[i] == 0 || !ids.Add(profileIds[i])) throw new ArgumentException("Invalid or duplicate profile ID.");
                Buffer.BlockCopy(BitConverter.GetBytes(profileIds[i]), 0, result, 10 + i * 4, 4);
            }
            return result;
        }

        internal static byte[] SerializeBazaarRequest(uint requestID, ushort itemType, ushort page)
        {
            if (requestID == 0 || itemType < 1 || itemType > 3) throw new ArgumentException("Invalid bazaar search.");
            var result = new byte[16];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(16U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_SEARCH;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(itemType).CopyTo(result, 12);
            BitConverter.GetBytes(page).CopyTo(result, 14);
            return result;
        }

        internal static (uint requestID, byte status, BazaarListing[] rows) DeserializeBazaar(PacketHeader header, byte[] buffer)
        {
            return ParseBazaarResponse(header, buffer, OP_CODE.BAZAAR_SEARCH_RES, 0);
        }

        internal static byte[] SerializeBazaarRegisterRequest(uint requestID, byte inventorySlot, ushort quantity, ulong totalDiamondPrice)
        {
            if (requestID == 0 || inventorySlot >= MAX_INVENTORY_ITEMS || quantity == 0 || totalDiamondPrice == 0)
                throw new ArgumentException("Invalid bazaar registration.");
            var result = new byte[23];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes((uint)result.Length).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_REGISTER;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            result[12] = inventorySlot;
            BitConverter.GetBytes(quantity).CopyTo(result, 13);
            BitConverter.GetBytes(totalDiamondPrice).CopyTo(result, 15);
            return result;
        }

        internal static (uint requestID, byte status) DeserializeBazaarRegister(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.BAZAAR_REGISTER_RES, 13))
                throw new ArgumentException("Invalid bazaar registration response.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            if (requestID == 0 || status > 5) throw new ArgumentException("Invalid bazaar registration result.");
            return (requestID, status);
        }

        internal static byte[] SerializeParryRequest(ulong requestID, ulong ownershipEpoch)
        {
            if (requestID == 0 || ownershipEpoch == 0) throw new ArgumentException("Invalid parry request.");
            var result = new byte[24];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(24U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.PARRY;
            result[7] = FLAG_SIMULATION;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(ownershipEpoch).CopyTo(result, 16);
            return result;
        }

        internal static (ulong requestID, ulong ownershipEpoch, byte status, uint windowRemainingTicks, uint cooldownRemainingTicks)
            DeserializeParry(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 33 || header.magic != MAGIC || header.length != 33 ||
                header.opcode != (byte)OP_CODE.PARRY_RES || header.flags != FLAG_SIMULATION)
                throw new ArgumentException("Invalid parry response.");
            ulong requestID = BitConverter.ToUInt64(buffer, 8), epoch = BitConverter.ToUInt64(buffer, 16);
            byte status = buffer[24];
            uint window = BitConverter.ToUInt32(buffer, 25), cooldown = BitConverter.ToUInt32(buffer, 29);
            if (requestID == 0 || epoch == 0 || status > 6 || window > cooldown || (status != 1 && status != 2 && (window != 0 || cooldown != 0)))
                throw new ArgumentException("Invalid parry result.");
            return (requestID, epoch, status, window, cooldown);
        }

        internal static byte[] SerializeItemUseRequest(ulong requestID, uint itemID)
        {
            if (requestID == 0 || itemID == 0)
                throw new ArgumentException("Invalid item use request.");
            var result = new byte[20];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(20U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.ITEM_USE;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(itemID).CopyTo(result, 16);
            return result;
        }

        internal static (ulong requestID, uint itemID, byte status, ushort remainingQuantity, uint cooldownRemainingTicks)
            DeserializeItemUse(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.ITEM_USE_RES, 27))
                throw new ArgumentException("Invalid item use response.");
            ulong requestID = BitConverter.ToUInt64(buffer, 8);
            uint itemID = BitConverter.ToUInt32(buffer, 16);
            byte status = buffer[20];
            if (requestID == 0 || itemID == 0 || status > 9)
                throw new ArgumentException("Invalid item use result.");
            return (requestID, itemID, status, BitConverter.ToUInt16(buffer, 21), BitConverter.ToUInt32(buffer, 23));
        }

        internal static (uint itemID, ushort grantedQuantity, ushort remainingQuantity, byte status)
            DeserializeItemReward(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.ITEM_REWARD, 17))
                throw new ArgumentException("Invalid item reward response.");
            uint itemID = BitConverter.ToUInt32(buffer, 8);
            ushort grantedQuantity = BitConverter.ToUInt16(buffer, 12);
            ushort remainingQuantity = BitConverter.ToUInt16(buffer, 14);
            byte status = buffer[16];
            if (itemID == 0 || status < 1 || status > 3 ||
                (status == 1 ? grantedQuantity == 0 || remainingQuantity < grantedQuantity : grantedQuantity != 0))
                throw new ArgumentException("Invalid item reward result.");
            return (itemID, grantedQuantity, remainingQuantity, status);
        }

        internal static byte DeserializeGoldReward(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.GOLD_REWARD, 9) || buffer[8] > 1)
                throw new ArgumentException("Invalid gold reward notification.");
            return buffer[8];
        }

        internal static byte[] SerializeWalletRequest(uint requestID)
        {
            if (requestID == 0) throw new ArgumentException("Invalid wallet request ID.");
            var result = new byte[12];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(12U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.WALLET_REQUEST;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            return result;
        }

        internal static (uint requestID, byte status, ulong gold) DeserializeWalletGold(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.WALLET_GOLD_RES, 21))
                throw new ArgumentException("Invalid wallet gold response.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            ulong gold = BitConverter.ToUInt64(buffer, 13);
            if (requestID == 0 || status > 1 || status == 0 && gold != 0)
                throw new ArgumentException("Invalid wallet gold result.");
            return (requestID, status, gold);
        }

        internal static (uint requestID, byte status, ulong diamond) DeserializeWalletDiamond(PacketHeader header, byte[] buffer)
        {
            if (!HasExactResponse(header, buffer, OP_CODE.WALLET_DIAMOND_RES, 21))
                throw new ArgumentException("Invalid wallet diamond response.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            ulong diamond = BitConverter.ToUInt64(buffer, 13);
            if (requestID == 0 || status > 1 || status == 0 && diamond != 0)
                throw new ArgumentException("Invalid wallet diamond result.");
            return (requestID, status, diamond);
        }

        private static bool HasExactResponse(PacketHeader header, byte[] buffer, OP_CODE opcode, uint length)
        {
            if (buffer == null || buffer.Length != length || header.magic != MAGIC || header.length != length ||
                header.opcode != (byte)opcode || header.flags != 0) return false;
            var actual = ExtractHeader(buffer);
            return actual.magic == header.magic && actual.length == header.length && actual.opcode == header.opcode && actual.flags == header.flags;
        }

        internal static byte[] SerializeBazaarBuyRequest(uint requestID, ulong listingID)
        {
            if (requestID == 0 || listingID == 0) throw new ArgumentException("Invalid bazaar buy.");
            var result = new byte[20];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(20U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_BUY;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(listingID).CopyTo(result, 12);
            return result;
        }

        internal static byte[] SerializeEquipmentRequest(ulong requestID, ulong ownershipEpoch)
        {
            if (requestID == 0 || ownershipEpoch == 0) throw new ArgumentException("Invalid equipment read.");
            var bytes = new byte[24];
            BitConverter.GetBytes(MAGIC).CopyTo(bytes, 0); BitConverter.GetBytes(24U).CopyTo(bytes, 2);
            bytes[6] = (byte)OP_CODE.EQUIPMENT_GET;
            BitConverter.GetBytes(requestID).CopyTo(bytes, 8); BitConverter.GetBytes(ownershipEpoch).CopyTo(bytes, 16);
            return bytes;
        }

        internal static byte[] SerializeEquipItemRequest(ulong requestID, ulong ownershipEpoch, byte slot, uint itemID)
        {
            if (requestID == 0 || ownershipEpoch == 0 || slot > 2)
                throw new ArgumentException("Invalid equipment change.");
            var bytes = new byte[29];
            BitConverter.GetBytes(MAGIC).CopyTo(bytes, 0); BitConverter.GetBytes(29U).CopyTo(bytes, 2);
            bytes[6] = (byte)OP_CODE.EQUIPMENT_SET;
            BitConverter.GetBytes(requestID).CopyTo(bytes, 8); BitConverter.GetBytes(ownershipEpoch).CopyTo(bytes, 16);
            bytes[24] = slot; BitConverter.GetBytes(itemID).CopyTo(bytes, 25);
            return bytes;
        }

        internal static (ulong requestID, ulong ownershipEpoch, byte operation, byte status, byte slot, EquipmentStateView state) DeserializeEquipment(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 46 || header.magic != MAGIC || header.length != 46 ||
                header.opcode != (byte)OP_CODE.EQUIPMENT_RES || header.flags != 0)
                throw new ArgumentException("Invalid equipment response envelope.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched equipment response header.");
            ulong requestID = BitConverter.ToUInt64(buffer, 8), epoch = BitConverter.ToUInt64(buffer, 16);
            byte operation = buffer[24], status = buffer[25], slot = buffer[26];
            var state = new EquipmentStateView {
                WeaponID = BitConverter.ToUInt32(buffer, 27), ShieldID = BitConverter.ToUInt32(buffer, 31), BodyID = BitConverter.ToUInt32(buffer, 35),
                BaseAttack = BitConverter.ToUInt16(buffer, 39), BonusAttack = BitConverter.ToUInt16(buffer, 41),
                EffectiveAttack = BitConverter.ToUInt16(buffer, 43), DefensePercent = buffer[45]
            };
            if (requestID == 0 || epoch == 0 || operation > 1 || status > 8 || slot > 2 || (operation == 0 && slot != 0) ||
                (status == 1 ? state.DefensePercent > 99 ||
                    (state.WeaponID != 0 && (state.WeaponID == state.ShieldID || state.WeaponID == state.BodyID)) ||
                    (state.ShieldID != 0 && state.ShieldID == state.BodyID) ||
                    Math.Min((uint)ushort.MaxValue, (uint)state.BaseAttack + state.BonusAttack) != state.EffectiveAttack ||
                    (state.WeaponID == 0 && state.BonusAttack != 0) || (state.ShieldID == 0 && state.BodyID == 0 && state.DefensePercent != 0) :
                    state.WeaponID != 0 || state.ShieldID != 0 || state.BodyID != 0 || state.BaseAttack != 0 || state.BonusAttack != 0 ||
                    state.EffectiveAttack != 0 || state.DefensePercent != 0))
                throw new ArgumentException("Invalid equipment response values.");
            return (requestID, epoch, operation, status, slot, state);
        }

        internal static byte[] SerializeBazaarOutboxListRequest(uint requestID)
        {
            if (requestID == 0) throw new ArgumentException("Invalid receipt list request.");
            var result = new byte[12];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(12U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_OUTBOX_LIST;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            return result;
        }

        internal static (uint requestID, byte status, ushort processingCount, BazaarOutboxItem[] rows) DeserializeBazaarOutboxList(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length < 17 || buffer.Length > 737 || header.magic != MAGIC ||
                header.length != buffer.Length || header.opcode != (byte)OP_CODE.BAZAAR_OUTBOX_LIST_RES || header.flags != 0)
                throw new ArgumentException("Invalid receipt list envelope.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched receipt list header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            ushort processing = BitConverter.ToUInt16(buffer, 13), count = BitConverter.ToUInt16(buffer, 15);
            if (requestID == 0 || status > 2 || count + processing > 30 || buffer.Length != 17 + count * 24 ||
                (status != 1 && (count != 0 || processing != 0)))
                throw new ArgumentException("Invalid receipt list result.");
            var rows = new BazaarOutboxItem[count];
            var events = new HashSet<ulong>();
            for (int i = 0, offset = 17; i < count; i++, offset += 24)
            {
                var row = new BazaarOutboxItem {
                    eventID = BitConverter.ToUInt64(buffer, offset), listingID = BitConverter.ToUInt64(buffer, offset + 8),
                    itemID = BitConverter.ToUInt32(buffer, offset + 16), quantity = BitConverter.ToUInt32(buffer, offset + 20)
                };
                if (row.eventID == 0 || row.listingID == 0 || row.itemID == 0 || row.quantity == 0 ||
                    row.quantity > ushort.MaxValue || !events.Add(row.eventID))
                    throw new ArgumentException("Invalid receipt item.");
                rows[i] = row;
            }
            return (requestID, status, processing, rows);
        }

        internal static byte[] SerializeBazaarCheckOutboxRequest(uint requestID)
        {
            if (requestID == 0) throw new ArgumentException("Invalid bazaar outbox request.");
            var result = new byte[12];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(12U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_CHECK_OUTBOX;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            return result;
        }

        internal static byte[] SerializeBazaarCancelListingRequest(uint requestID, ulong listingID)
        {
            if (requestID == 0 || listingID == 0) throw new ArgumentOutOfRangeException();
            var result = new byte[20];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(20U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_CANCEL_LISTING;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(listingID).CopyTo(result, 12);
            return result;
        }

        internal static (uint requestID, ulong listingID, byte status) DeserializeBazaarCancelListing(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 21 || header.magic != MAGIC || header.length != 21
                || header.opcode != (byte)OP_CODE.BAZAAR_CANCEL_LISTING_RES || header.flags != 0)
                throw new ArgumentException("Invalid marketplace cancel response.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched marketplace cancel response header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            ulong listingID = BitConverter.ToUInt64(buffer, 12);
            byte status = buffer[20];
            if (requestID == 0 || listingID == 0 || (status != 0 && status != 1 && status != 5))
                throw new ArgumentException("Invalid marketplace cancel response values.");
            return (requestID, listingID, status);
        }

        internal static (uint requestID, ulong listingID, byte status, uint itemID, uint quantity, ulong diamondSpent) DeserializeBazaarBuy(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 37 || header.magic != MAGIC || header.length != 37 ||
                header.opcode != (byte)OP_CODE.BAZAAR_BUY_RES || header.flags != 0)
                throw new ArgumentException("Invalid bazaar buy response envelope.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched bazaar buy header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            ulong listingID = BitConverter.ToUInt64(buffer, 12);
            byte status = buffer[20];
            uint itemID = BitConverter.ToUInt32(buffer, 21), quantity = BitConverter.ToUInt32(buffer, 25);
            ulong amount = BitConverter.ToUInt64(buffer, 29);
            if (requestID == 0 || listingID == 0 || (status != 0 && status != 1 && status != 3 && status != 4 && status != 5) ||
                (status == 1 ? itemID == 0 || quantity == 0 : itemID != 0 || quantity != 0 || amount != 0))
                throw new ArgumentException("Invalid bazaar buy result.");
            return (requestID, listingID, status, itemID, quantity, amount);
        }

        internal static (uint requestID, byte status, uint delivered, uint duplicated, uint blocked) DeserializeBazaarCheckOutbox(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 25 || header.magic != MAGIC || header.length != 25 ||
                header.opcode != (byte)OP_CODE.BAZAAR_CHECK_OUTBOX_RES || header.flags != 0)
                throw new ArgumentException("Invalid bazaar outbox response envelope.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched bazaar outbox header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            uint delivered = BitConverter.ToUInt32(buffer, 13), duplicated = BitConverter.ToUInt32(buffer, 17), blocked = BitConverter.ToUInt32(buffer, 21);
            if (requestID == 0 || status > 1 || (ulong)delivered + duplicated + blocked > 30)
                throw new ArgumentException("Invalid bazaar outbox result.");
            return (requestID, status, delivered, duplicated, blocked);
        }

        internal static byte[] SerializeBazaarClaimRequest(uint requestID, ulong listingID)
        {
            if (requestID == 0 || listingID == 0) throw new ArgumentException("Invalid bazaar claim.");
            var result = new byte[20];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(20U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_CLAIM;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            BitConverter.GetBytes(listingID).CopyTo(result, 12);
            return result;
        }

        internal static (uint requestID, ulong listingID, byte status, ulong diamondClaimed) DeserializeBazaarClaim(PacketHeader header, byte[] buffer)
        {
            if (buffer == null || buffer.Length != 29 || header.magic != MAGIC || header.length != 29 ||
                header.opcode != (byte)OP_CODE.BAZAAR_CLAIM_RES || header.flags != 0)
                throw new ArgumentException("Invalid bazaar claim response envelope.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched bazaar claim header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            ulong listingID = BitConverter.ToUInt64(buffer, 12);
            byte status = buffer[20];
            ulong amount = BitConverter.ToUInt64(buffer, 21);
            if (requestID == 0 || listingID == 0 || status > 4 || status != 1 && amount != 0)
                throw new ArgumentException("Invalid bazaar claim result.");
            return (requestID, listingID, status, amount);
        }

        internal static byte[] SerializeBazaarMyListRequest(uint requestID)
        {
            if (requestID == 0) throw new ArgumentException("Invalid bazaar my-list request ID.");
            var result = new byte[12];
            BitConverter.GetBytes(MAGIC).CopyTo(result, 0);
            BitConverter.GetBytes(12U).CopyTo(result, 2);
            result[6] = (byte)OP_CODE.BAZAAR_MY_LIST;
            BitConverter.GetBytes(requestID).CopyTo(result, 8);
            return result;
        }

        internal static (uint requestID, byte status, BazaarListing[] rows) DeserializeBazaarMyList(PacketHeader header, byte[] buffer)
        {
            return ParseBazaarResponse(header, buffer, OP_CODE.BAZAAR_MY_LIST_RES, 2);
        }

        private static (uint requestID, byte status, BazaarListing[] rows) ParseBazaarResponse(PacketHeader header, byte[] buffer, OP_CODE opcode, byte maxRowStatus)
        {
            if (buffer == null || header.magic != MAGIC || header.opcode != (byte)opcode || header.flags != 0 ||
                buffer.Length < 15 || buffer.Length > 1185 || header.length != buffer.Length)
                throw new ArgumentException("Invalid bazaar response length or flags.");
            var actual = ExtractHeader(buffer);
            if (actual.magic != header.magic || actual.length != header.length || actual.opcode != header.opcode || actual.flags != header.flags)
                throw new ArgumentException("Mismatched bazaar response header.");
            uint requestID = BitConverter.ToUInt32(buffer, 8);
            byte status = buffer[12];
            ushort count = BitConverter.ToUInt16(buffer, 13);
            if (requestID == 0 || status > 1 || count > 30 || status == 0 && count != 0 || buffer.Length != 15 + 39 * count)
                throw new ArgumentException("Invalid bazaar response count or status.");
            var rows = new BazaarListing[count];
            var ids = new HashSet<ulong>();
            for (int i = 0; i < count; i++)
            {
                rows[i] = ReadStruct<BazaarListing>(buffer, 15 + 39 * i);
                var row = rows[i];
                if (row.listingID == 0 || row.sellerCharacterID == 0 || row.itemID == 0 || row.quantity == 0 ||
                    row.status > maxRowStatus || !ids.Add(row.listingID))
                    throw new ArgumentException("Invalid bazaar listing.");
            }
            return (requestID, status, rows);
        }

        // 고정 길이 패킷
        internal static STPacket<T> Deserialize<T>(PacketHeader header, byte[] buffer) where T : struct
        {
            int headerSize = Marshal.SizeOf<PacketHeader>();
            int bodySize = (int)(header.length - headerSize);

            if (bodySize < Marshal.SizeOf<T>())
                throw new ArgumentException("Byte array too small " + bodySize + " " + Marshal.SizeOf<T>());

            STPacket<T> packet = new STPacket<T>();
            packet.header = header;

            if (bodySize > 0)
            {
                byte[] bodyBytes = new byte[bodySize];
                Array.Copy(buffer, headerSize, bodyBytes, 0, bodySize);
                packet.body = ByteArrayToStructure<T>(bodyBytes);
            }
            else
            {
                packet.body = default(T);
            }

            return packet;
        }
        public static T ReadStruct<T>(byte[] buffer, int offset) where T : struct
        {
            int size = Marshal.SizeOf<T>();
            byte[] slice = new byte[size];
            Buffer.BlockCopy(buffer, offset, slice, 0, size);
            return ByteArrayToStructure<T>(slice);
        }

        // 가변 길이 패킷, T는 필드 타입
        public static (ushort count, ushort zoneID, ulong generation, T[] items) DeserializeVariablePacket<T> (PacketHeader header, byte[] buffer) where T : struct
        {
            int offset = Marshal.SizeOf<PacketHeader>();
            if (buffer == null || header.flags != FLAG_SIMULATION || header.length != buffer.Length || buffer.Length < offset + 12)
                throw new ArgumentException("Invalid variable packet length.");

            ushort count = BitConverter.ToUInt16(buffer, offset);
            ushort zoneID = BitConverter.ToUInt16(buffer, offset + 2);
            ulong generation = BitConverter.ToUInt64(buffer, offset + 4);
            if (zoneID < 1 || zoneID > 6 || generation == 0)
                throw new ArgumentException("Invalid simulation zone identity.");
            offset += 12;

            int itemSize = Marshal.SizeOf<T>();
            // Validate before allocating or reading any unmanaged struct.
            if ((long)offset + (long)count * itemSize != buffer.Length)
                throw new ArgumentException("Invalid variable packet count or item length.");
            T[] items = new T[count];

            for (int i = 0; i < count; i++)
            {
                items[i] = ReadStruct<T>(buffer, offset);
                offset += itemSize;
            }

            if (typeof(T) == typeof(ActionResultField))
                foreach (var action in (ActionResultField[])(object)items)
                    if (float.IsNaN(action.aimAngle) || float.IsInfinity(action.aimAngle) || action.aimAngle < 0 || action.aimAngle >= 360)
                        throw new ArgumentException("Invalid skill aim angle.");
            return (count, zoneID, generation, items);
        }

        public static (ushort count, ushort zoneID, ulong generation, ulong ownershipEpoch, ulong bootstrapID, bool bootstrapEnd, T[] items)
            DeserializeFullSnapshot<T>(PacketHeader header, byte[] buffer) where T : struct
        {
            const int snapshotHeaderSize = 29;
            int offset = Marshal.SizeOf<PacketHeader>();
            if (buffer == null || header.flags != FLAG_SIMULATION || header.length != buffer.Length || buffer.Length < offset + snapshotHeaderSize)
                throw new ArgumentException("Invalid full snapshot length.");
            ushort count = BitConverter.ToUInt16(buffer, offset);
            ushort zoneID = BitConverter.ToUInt16(buffer, offset + 2);
            ulong generation = BitConverter.ToUInt64(buffer, offset + 4);
            ulong ownershipEpoch = BitConverter.ToUInt64(buffer, offset + 12);
            ulong bootstrapID = BitConverter.ToUInt64(buffer, offset + 20);
            byte bootstrapEnd = buffer[offset + 28];
            if (zoneID < 1 || zoneID > 6 || generation == 0 || bootstrapEnd > 1 ||
                (bootstrapID == 0) != (ownershipEpoch == 0))
                throw new ArgumentException("Invalid full snapshot identity.");
            offset += snapshotHeaderSize;
            int itemSize = Marshal.SizeOf<T>();
            if ((long)offset + (long)count * itemSize != buffer.Length)
                throw new ArgumentException("Invalid full snapshot count or item length.");
            T[] items = new T[count];
            for (int i = 0; i < count; i++, offset += itemSize)
                items[i] = ReadStruct<T>(buffer, offset);
            return (count, zoneID, generation, ownershipEpoch, bootstrapID, bootstrapEnd != 0, items);
        }

        internal static STPacket<ZoneChangeResponseBody> DeserializeZoneChange(PacketHeader header, byte[] buffer)
        {
            if (header.flags != FLAG_SIMULATION || header.length != 47 || buffer.Length != 47)
                throw new ArgumentException("Invalid zone response length or flags.");
            var packet = Deserialize<ZoneChangeResponseBody>(header, buffer);
            var body = packet.body;
            if (body.resStatus > (byte)ZoneChangeStatus.Lobby ||
                body.resStatus == (byte)ZoneChangeStatus.Lobby && (body.zoneID != 0 || body.zoneGeneration != 0 ||
                    body.zoneInternalID != 0 || body.ownershipEpoch == 0) ||
                body.resStatus == (byte)ZoneChangeStatus.Field && (body.zoneID < 1 || body.zoneID > 6 ||
                body.zoneGeneration == 0 || body.ownershipEpoch == 0 || body.zoneInternalID == 0 || body.zoneInternalID == uint.MaxValue ||
                float.IsNaN(body.startX) || float.IsInfinity(body.startX) || float.IsNaN(body.startY) || float.IsInfinity(body.startY)))
                throw new ArgumentException("Invalid zone response identity.");
            return packet;
        }
    }
}
