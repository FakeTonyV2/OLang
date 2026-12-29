# A C++ inference engine for mixed LLM workloads

**Project question**  
How many requests per second can one GPU serve within a latency budget when short conversations compete with long prompts for compute and KV cache space?

**First experiment**  
Start eight requests generating long replies. While they decode, inject a 4,096-token prompt. Compare processing that prompt in one pass with processing it in chunks of 128, 256, 512 and 1,024 tokens. Measure the largest pause in each existing stream and the time until the new request receives its first token. Plot both against chunk size. Repeat at several arrival rates before choosing a default.

**Hypothesis**  
Smaller chunks should reduce pauses for existing users. They may also delay the new user's first token or reduce prefill throughput. A useful result identifies where that tradeoff changes, including conditions where chunking loses.

## What to build

Use C++20 for the serving runtime, with CMake and a CPU-only build target. Keep Python for Hugging Face reference outputs, vLLM benchmarks, workload generation and analysis. The first native executable accepts token IDs, runs an entire workload and writes timestamped events. An HTTP server can come later.

| Component | Own it | Reuse initially |
|---|---|---|
| Request lifecycle | Admission, queuing, iteration scheduling, cancellation, timeouts, finish reasons | A monotonic clock and deterministic event replay |
| Cache | Capacity accounting, allocation, logical-to-physical mapping, safe reuse | ATen storage and CUDA events |
| Model | Checkpoint mapping, layer order, projections, normalization, RoPE, masking, greedy selection | LibTorch/ATen tensor operations, a tested safetensors reader |
| GPU execution | Batch metadata, positions, cache writes, execution boundaries | Library GEMMs and attention, then CUDA C++ for a measured bottleneck |
| Validation | Fixtures, tolerances, trace comparisons, regression reports | Python Transformers and pinned tokenizer for golden data |

Keep the scheduler independent of GPU and tensor headers. One iteration consumes arrivals and completion events, chooses work under token and memory budgets, submits one batch plan, then consumes the executor's results. A fake executor lets the same scheduler run on a laptop. Simulated timings can test logic and explore policies. Only measured runs support GPU performance claims.

A batch plan carries request IDs, token ranges, absolute positions, valid KV lengths and, when paging is enabled, block tables. The executor owns GPU buffers and streams. Cancellation suppresses future output immediately. Blocks remain unavailable for reuse until outstanding GPU reads and writes finish.

**Language alternative.** If learning Zig becomes a primary objective, implement the scheduler, allocator and replay tool in Zig. Use a small C ABI with opaque handles, flat batch descriptors, explicit ownership and completion events around a C++/CUDA executor. Cross that boundary once per batch. Keep one implementation of each component.

## Milestones and exit tests

| Stage | Deliverable | Evidence required to advance |
|---|---|---|
| 0. Establish baselines | Pin Llama 3.2 3B, tokenizer and workload revisions. Capture reference logits and a vLLM serving run. | A repeatable command, environment manifest, trace and raw observations. Separate engine timings from HTTP timings. |
| 1. Build the runtime on CPU | Fake executor, FCFS queue, fixed slots, token budget, bounded admission and event log. | Replay a mixed trace. Admit a waiting request on the iteration after a slot frees. Test cancellation in flight, duplicate completion, oversized requests and exhaustion. |
| 2. Execute Llama | Tiny FP32 reference, then 1B or 3B weights, greedy decoding, contiguous KV, prefill and one-token decode. | Compare full recomputation with cached decoding at identical prefixes. Verify individual and mixed batches, including unequal prompt lengths and reordered slots. |
| 3. Run the first experiment | Compare static batches with continuous admission. Under continuous admission, vary prefill chunk size. | Publish the pause-versus-first-token plot and a goodput curve. Explain the dominant delay with a timeline. Keep the cache layout fixed. |
| 4. Introduce paging | Add block tables and an attention implementation that reads them directly. | Check partial final blocks, shuffled physical pages, allocation failure and safe reuse. Compare with contiguous KV at equal memory budgets. Report wasted capacity and overhead. |
| 5. Add a second family | Add a Qwen3 adapter. Run 4B for development and 8B for capacity tests. | Both sizes use the same Qwen3 implementation. Scheduler and allocator stay unchanged. Repeat a representative workload and explain any change in capacity. |
| 6. Serve and stress | Add a narrow streaming completions endpoint, cancellation on disconnect, bounded queues and request metrics. | Run identical client traffic against the engine and vLLM. Demonstrate overload, explicit rejection and recovery after the burst. |

**The first release ends at Stage 3 with reproducible results.** Finish that experiment before expanding model coverage. If native GPU setup is taking over the project, run the C++ scheduler with a Python/PyTorch batch executor through one binding per iteration, then replace the executor separately.

## Correctness and memory

Parse a checkpoint through a family adapter into a validated model specification. Read numerical settings from the checkpoint, resolve documented family defaults, and fail clearly on unsupported features. Keep architectural semantics in the adapter and layer construction code.

- **Llama 3.2.** Include Llama 3 RoPE scaling, tied-weight handling and grouped-query attention. Start with token IDs to isolate model math from templates and stop rules.
- **Qwen3.** Apply per-head Q/K normalization before RoPE. Size the query projection using the number of query heads times head dimension. The 4B checkpoint has hidden width 2,560 and query width 4,096. The 8B checkpoint has width 4,096 for both.
- **Gemma 3 4B.** Optional text-only extension. Read the nested text configuration and handle its activation, normalization, embedding scaling and local/global attention. Test window boundaries against full storage with a correct mask before reclaiming old local KV entries.
- **Tiny tests.** Use two layers, four query heads, two KV heads, head dimension 32 and hidden width 128. Add a second fixture with hidden width 96 and query width 128. Maintain a separate realistic-head-size GPU test.

Compare logits on fixed, teacher-forced prefixes with absolute and relative tolerances calibrated per dtype against a reference. Record maximum error, top-1 agreement and the reference margin at the first mismatch. Use a 100-token greedy continuation as a smoke test. Include negative tests for wrong position offsets and stale cache slots. For cached attention, a query at absolute position p may attend only to valid keys at positions up to p.

For full attention without sharing, KV bytes per resident token equal 2 × layers × KV heads × head dimension × bytes per element. Both Qwen3 sizes use 36 layers, 8 KV heads and dimension 128. At two bytes per element, each token costs **144 KiB**. A 4,096-token sequence takes **576 MiB** and 32 such sequences consume **18 GiB** in KV alone.

Measure free memory after weight loading, reserve space for peak activations, workspaces and allocator overhead, then derive a block budget. Budget for generated tokens too. Start with conservative reservations for the requested maximum length. Track reservations separately from physical allocations. Later compare incremental admission with an explicit policy for memory pressure.

## Benchmark protocol

1. **Separate comparisons.** Use Transformers as a numerical reference. Compare native prefill and decode timings at matched boundaries. Use the same streaming client for comparisons with vLLM. Pin model, tokenizer, dtype, token IDs, generation limits, EOS handling, backend versions and cache settings. Rerun the baseline on the same GPU after environment changes.
2. **Control the load.** Start with 128-input/128-output chat and 4,096-input/128-output long prompts, then an 80/20 mix. Use distinct prefixes unless testing reuse. Sweep fixed concurrency for saturation and independently scheduled arrivals for queueing. Record actual send times and replay a fixed seed. Include a burst followed by a quiet period.
3. **Define success before tuning.** An illustrative qualifying request completes successfully with time to first token (TTFT) ≤ 1 s and mean time per subsequent output token (TPOT) ≤ 50 ms. Goodput equals qualifying requests divided by elapsed seconds. Report the qualifying fraction of all offered requests, including failures and rejections in the denominator. Freeze thresholds after a pilot. Report each workload class separately.
4. **Expose stalls.** TPOT equals (last token time − first token time) / (output tokens − 1) for outputs of at least two tokens. Separately measure individual token gaps, longest per-request pause, queue time, prefill time, live KV blocks, batch composition, output tokens/s and rejection rate. Label client chunk gaps separately when one stream event contains multiple tokens.
5. **Make runs auditable.** Separate warmup, steady state and drain. Document the measurement window and account for unfinished requests. Repeat key points at least three times, show variation and publish sample counts alongside percentiles. Use CUDA events for device work and a monotonic host clock for user-visible latency. Inspect a profiler timeline before attributing saturation to any component.

## First five tickets

- [ ] Create CMake targets for the CPU runtime, unit tests and optional GPU executor. Keep the Colab notebook limited to setup, build and execution.
- [ ] Define a versioned workload and event format. Commit a deterministic trace containing short requests, a long arrival, a cancellation and overload.
- [ ] Capture tiny reference fixtures and one vLLM baseline. Record exact revisions, GPU, driver, CUDA, package versions and command line.
- [ ] Implement a fake executor and two-slot scheduler. Prove that a short request frees its slot while a long request keeps decoding. Prove that cancellation cannot cause early block reuse.
- [ ] Load a tiny Llama checkpoint in C++ and compare the first forward pass with the reference. Keep fast CPU tests independent of downloads.

Use the laptop for CPU work and Colab for interactive GPU experiments when available. Time setup separately from model execution. Use a dedicated GPU host for sustained service tests. Keep secrets and weights out of Git. Report compute units per million output tokens separately from dollar costs unless an actual paid rate is available.

## After the first release

Choose one extension based on the observed bottleneck. For CPU launch gaps, test CUDA Graphs. For repeated prompts, test prefix sharing. For memory pressure, compare quantized weights and KV formats independently. For distributed serving, route requests across two independent replicas before studying tensor parallelism. Compare shortest queue with estimated outstanding token work under skewed requests. Keep speculative decoding separate until the baseline is stable enough to measure its incremental benefit.

## Implementation references

- [PyTorch C++ frontend](https://docs.pytorch.org/cppdocs/frontend) and [NVIDIA cuDNN attention API](https://docs.nvidia.com/cudnn/operations/Attention/). Check support for the installed GPU, dtype and page layout before committing to a backend.
- [Qwen3 4B configuration](https://huggingface.co/Qwen/Qwen3-4B/blob/main/config.json), [8B configuration](https://huggingface.co/Qwen/Qwen3-8B/blob/main/config.json) and [reference attention implementation](https://github.com/huggingface/transformers/blob/main/src/transformers/models/qwen3/modeling_qwen3.py).
- [Llama 3.2 3B configuration mirror](https://huggingface.co/unsloth/Llama-3.2-3B/blob/main/config.json) and [Gemma 3 4B configuration mirror](https://huggingface.co/unsloth/gemma-3-4b-it/blob/main/config.json). Verify against the precise checkpoint used for each run.
- [vLLM scheduling and tuning](https://docs.vllm.ai/en/stable/configuration/optimization/), [benchmark definitions](https://docs.vllm.ai/en/stable/benchmarking/cli/) and [serving benchmark options](https://docs.vllm.ai/en/latest/cli/bench/serve/).
- [Google Colab resource and service restrictions](https://research.google.com/colaboratory/faq.html), [Zig interoperability](https://ziglang.org/learn/overview/) and [ZML](https://github.com/zml/zml).

