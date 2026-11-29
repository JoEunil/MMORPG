using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using ClientCore.PacketHelper;

namespace ClientCore
{
    public struct DeltaEntity<T>
    {
        public T State;
        public bool IsAddition;
        public DeltaEntity(T state, bool isAddition) { State = state; IsAddition = isAddition; }
    }

    // Reused during one synchronous main-thread callback; consumers must not retain its lists.
    public sealed class DeltaFrame<TState, TId>
    {
        internal readonly List<DeltaEntity<TState>> Changed = new List<DeltaEntity<TState>>();
        internal readonly List<TId> Removed = new List<TId>();
        public IReadOnlyList<DeltaEntity<TState>> States => Changed;
        public IReadOnlyList<TId> RemovedIds => Removed;
        private readonly HashSet<TId> removedKeys = new HashSet<TId>();
        internal void Clear() { Changed.Clear(); Removed.Clear(); removedKeys.Clear(); }
        internal void Remove(TId id) { if (removedKeys.Add(id)) Removed.Add(id); }
    }

    internal static class DeltaValue
    {
        [StructLayout(LayoutKind.Explicit)]
        private struct Bits { [FieldOffset(0)] public uint Integer; [FieldOffset(0)] public float Single; }
        public static float Float(uint value) => new Bits { Integer = value }.Single;
        public static bool Finite(float value) => !float.IsNaN(value) && !float.IsInfinity(value);
    }

    public sealed class CharacterDeltaAssembler
    {
        private struct Candidate
        {
            public FullStateField State;
            public bool IsAddition;
            public bool Removed;
            public bool Added;
            public bool Initialized;
        }
        private readonly Dictionary<uint, FullStateField> states = new Dictionary<uint, FullStateField>(2000);
        private readonly Dictionary<uint, Candidate> candidates = new Dictionary<uint, Candidate>(2000);
        private readonly DeltaFrame<FullStateField, uint> frame = new DeltaFrame<FullStateField, uint>();

        public void Clear() { states.Clear(); candidates.Clear(); frame.Clear(); }
        public void Forget(uint id) { states.Remove(id); }
        public void ObserveFull(FullStateField state) { if (Valid(state)) states[state.zoneInternalID] = state; }
        public bool Apply(ushort count, DeltaUpdateField[] updates, out DeltaFrame<FullStateField, uint> result)
        {
            result = frame;
            frame.Clear(); candidates.Clear();
            if (updates == null || count > updates.Length) return false;
            // Stage lifecycle operations first. No cached or visible object changes until this packet is validated.
            for (int i = 0; i < count; ++i)
            {
                var update = updates[i];
                uint id = update.zoneInternalID;
                ushort field = update.fieldID;
                if (field != DeltaControlFields.Add && field != DeltaControlFields.Remove) continue;
                candidates.TryGetValue(id, out var pending);
                if (field == DeltaControlFields.Add) pending.Added = true;
                else pending.Removed = true;
                candidates[id] = pending;
            }
            // Initialize once after both operations are known; Add's omitted fields retain protocol defaults.
            for (int i = 0; i < count; ++i)
            {
                var update = updates[i];
                uint id = update.zoneInternalID;
                ushort field = update.fieldID;
                uint value = update.fieldVal;
                if (!candidates.TryGetValue(id, out var candidate))
                {
                    if (!states.TryGetValue(id, out var known)) continue;
                    candidate = new Candidate { State = known };
                }
                if (!candidate.Initialized)
                {
                    bool known = states.TryGetValue(id, out var original);
                    candidate.State = candidate.Added ? new FullStateField { zoneInternalID = id } : original;
                    candidate.IsAddition = candidate.Added && (!candidate.Removed || !known);
                    candidate.Initialized = true;
                }
                candidates[id] = candidate;
                if (field == DeltaControlFields.Add || field == DeltaControlFields.Remove) continue;
                if (candidate.Removed && !candidate.Added) continue;
                switch (field)
                {
                    case 0: candidate.State.hp = unchecked((int)value); break;
                    case 1: candidate.State.mp = unchecked((int)value); break;
                    case 2: candidate.State.maxHp = unchecked((int)value); break;
                    case 3: candidate.State.maxMp = unchecked((int)value); break;
                    case 4: candidate.State.exp = value; break;
                    case 5: if (value > ushort.MaxValue) return false; candidate.State.level = (ushort)value; break;
                    case 6: if (value > 3) return false; candidate.State.dir = (byte)value; break;
                    case 7: candidate.State.x = DeltaValue.Float(value); break;
                    case 8: candidate.State.y = DeltaValue.Float(value); break;
                    case 9: candidate.State.profileVersion = value; break;
                    case DeltaControlFields.CharacterProfileId: candidate.State.profileId = value; break;
                    default: continue;
                }
                candidates[id] = candidate;
            }
            foreach (var pair in candidates)
                if ((!pair.Value.Removed || pair.Value.Added) && !Valid(pair.Value.State)) return false;
            foreach (var pair in candidates)
            {
                var candidate = pair.Value;
                if (candidate.Removed && !candidate.Added)
                {
                    states.Remove(pair.Key);
                    frame.Remove(pair.Key);
                }
                else
                {
                    states[pair.Key] = candidate.State;
                    frame.Changed.Add(new DeltaEntity<FullStateField>(candidate.State, candidate.IsAddition));
                }
            }
            return true;
        }
        private static bool Valid(FullStateField state) => state.zoneInternalID != 0 && state.mp >= 0 && state.maxMp >= 0 && state.mp <= state.maxMp && state.hp >= 0 && state.maxHp > 0 && state.hp <= state.maxHp &&
            state.dir <= 3 && DeltaValue.Finite(state.x) && DeltaValue.Finite(state.y);
    }

    public sealed class MonsterDeltaAssembler
    {
        private struct Candidate
        {
            public MonsterFullField State;
            public bool IsAddition;
            public bool Removed;
            public bool Added;
            public bool Initialized;
        }
        private readonly Dictionary<ushort, MonsterFullField> states = new Dictionary<ushort, MonsterFullField>(1000);
        private readonly Dictionary<ushort, Candidate> candidates = new Dictionary<ushort, Candidate>(1000);
        private readonly DeltaFrame<MonsterFullField, ushort> frame = new DeltaFrame<MonsterFullField, ushort>();

        public void Clear() { states.Clear(); candidates.Clear(); frame.Clear(); }
        public void Forget(ushort id) { states.Remove(id); }
        public void ObserveFull(MonsterFullField state) { if (Valid(state)) states[state.internalId] = state; }
        public bool Apply(ushort count, MonsterDeltaField[] updates, out DeltaFrame<MonsterFullField, ushort> result)
        {
            result = frame;
            frame.Clear(); candidates.Clear();
            if (updates == null || count > updates.Length) return false;
            // Stage lifecycle operations first. No cached or visible object changes until this packet is validated.
            for (int i = 0; i < count; ++i)
            {
                var update = updates[i];
                ushort id = update.internalId;
                ushort field = update.fieldId;
                if (field != DeltaControlFields.Add && field != DeltaControlFields.Remove) continue;
                candidates.TryGetValue(id, out var pending);
                if (field == DeltaControlFields.Add) pending.Added = true;
                else pending.Removed = true;
                candidates[id] = pending;
            }
            // Initialize once after both operations are known; Add's omitted fields retain protocol defaults.
            for (int i = 0; i < count; ++i)
            {
                var update = updates[i];
                ushort id = update.internalId;
                ushort field = update.fieldId;
                uint value = update.fieldVal;
                if (!candidates.TryGetValue(id, out var candidate))
                {
                    if (!states.TryGetValue(id, out var known)) continue;
                    candidate = new Candidate { State = known };
                }
                if (!candidate.Initialized)
                {
                    bool known = states.TryGetValue(id, out var original);
                    candidate.State = candidate.Added ? new MonsterFullField { internalId = id } : original;
                    candidate.IsAddition = candidate.Added && (!candidate.Removed || !known);
                    candidate.Initialized = true;
                }
                candidates[id] = candidate;
                if (field == DeltaControlFields.Add || field == DeltaControlFields.Remove) continue;
                if (candidate.Removed && !candidate.Added) continue;
                switch (field)
                {
                    case 0: candidate.State.hp = unchecked((int)value); break;
                    case 1: candidate.State.x = DeltaValue.Float(value); break;
                    case 2: candidate.State.y = DeltaValue.Float(value); break;
                    case 3: if (value > 3) return false; candidate.State.dir = (byte)value; break;
                    case DeltaControlFields.MonsterMaxHp: candidate.State.maxHp = unchecked((int)value); break;
                    case DeltaControlFields.MonsterAttacked: candidate.State.attacked = value; break;
                    case DeltaControlFields.MonsterType: if (value > ushort.MaxValue) return false; candidate.State.monsterId = (ushort)value; break;
                    default: continue;
                }
                candidates[id] = candidate;
            }
            foreach (var pair in candidates)
                if ((!pair.Value.Removed || pair.Value.Added) && !Valid(pair.Value.State)) return false;
            foreach (var pair in candidates)
            {
                var candidate = pair.Value;
                if (candidate.Removed && !candidate.Added)
                {
                    states.Remove(pair.Key);
                    frame.Remove(pair.Key);
                }
                else
                {
                    states[pair.Key] = candidate.State;
                    frame.Changed.Add(new DeltaEntity<MonsterFullField>(candidate.State, candidate.IsAddition));
                }
            }
            return true;
        }
        private static bool Valid(MonsterFullField state) => state.hp >= 0 && state.maxHp > 0 && state.hp <= state.maxHp &&
            state.dir <= 3 && DeltaValue.Finite(state.x) && DeltaValue.Finite(state.y);
    }
}
