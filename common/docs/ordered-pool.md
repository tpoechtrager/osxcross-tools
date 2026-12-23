# Ordered pool

Use `util::OrderedPool` when jobs can run in parallel but their results must come out in
submission order.  
For example, an archive writer can compress several blocks at once and
still write them in file order.

1. Call `submit()` with an `OrderedJob` on the producer thread.
2. Call `take()` on a separate consumer thread to receive the next result.
3. Call `close()` after the last submission.  
   Once the consumer has drained the queue,
   `take()` returns a null pointer.

The pool counts a job against `capacity` until the consumer takes it.  
A full pool blocks `submit()`, which bounds the number of results waiting in memory.  
Call `abort()` after an error to wake both threads.
