# Keeping the traced scene's list while walking

Standing still, the kept slots (docs/ideas/persistent-instances.md) make the path traced valley slope cheap for the processor.
On foot, plants come and go every frame, and three things then cost about as much as before slots. On a 4090's machine
(28 Dec, one run), from still to walking at 8 m/s: RT Multimesh Merge 2.1 to 10.8 ms, Cage Builds 0.8 to 2.3, Acceleration
Structures 0.2 to 1.6.

## What others do

- **Places that are used again.** Segregated fits: free ranges are listed by size class, the class is found from the number's
  leading bits, and neighbours that are free are joined (boundary tags, Knuth). Masmano et al., *TLSF: a New Dynamic Memory
  Allocator for Real-Time Systems* (2004); Aaltonen's
  [OffsetAllocator](https://github.com/sebbbi/OffsetAllocator) (2023) for GPU ranges, used by Bevy for its meshes.
- **Keep the scene on the GPU and send what changed.** Unreal's GPU Scene, see docs/ideas/settled-buffers.md.

## As built (28 Dec)

1. **Freed ranges are used again** (`GrowingRangePool`). A slot that went left a hole in the entries, rows, record jobs and
   plants; when holes were a third of the list, all slots were dropped and gathered again in one frame. A new slot now
   takes a hole that fits. A range given back is only taken again from the next build on, as this build may still read it.
   All slots are dropped only when the holes outgrow half of what is in use.
2. **A MultiMesh filled record by record has no false motion.** `set_instance_transform()` on a new MultiMesh starts from blank
   records, and the first frame's "previous" half was those: every copy seemed to have moved from the origin. That is a
   fault in the motion vectors, and it also kept such a MultiMesh out of the slots for two frames, with a row for every
   copy. The previous half of the first frame is now the current one.
3. **Only the record jobs that changed are sent.** A job keeps its place in the buffer. What depends on the other jobs (where
   its workgroups and records start) is a list apart of 12 bytes a live job, in which the shader searches its workgroup.

Counters: `rt_slot_entries_reused`, `rt_slot_entries_added`, `rt_slot_entries_free_percent`, `rt_slot_resets`,
`rt_mm_jobs_sent_total`, `rt_mm_job_frames_sent`.

## Measured (lavapipe on 4 cores, no GPU work; not timed on a 4090)

120 frames of walking at 8 m/s over the slope, default settings, one run each. Medians of the 30-frame lines are a guide only;
the whole frame's time is noise there.

| | before | after |
|---|---|---|
| times all slots were dropped, start included | 2 | 1 |
| entries that took a freed place | 0 | about 78,000 |
| rows of the frame's own | 31,000 to 45,000 | about 1,300 |
| their size | 5.5 to 8.0 MB | 0.23 MB |
| record jobs sent, a frame | all, about 16,400 | about 700, start included |

- `docs/bench/persistent_mm --scene=stream` (in `tools/precheck.sh`): plots of plants, lumps and balls, two leave and two come
  every frame. 0 px between slots on and off, also with the motion vectors drawn, and no job on the GPU differs from one made
  afresh (`BERLENGA_CAGE_JOBS_VALIDATE=1`).

## Left

- Of the walking frame's 58 ms on that machine, about 15 are the scene's scripts, 7 physics and 35 drawing. In drawing: the
  capture plan (6 ms), new plants' tetrahedral cages, and the acceleration structures themselves.
- The walk's longest frames (204 ms) are probably the frames that dropped all slots. Not shown yet.
