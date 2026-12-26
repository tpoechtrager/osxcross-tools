# Ordered pool

`util::OrderedPool` runs jobs in parallel and returns the results in the order in which you added the jobs.  
For example, `xc-sdk-gen` can compress several blocks at once and still write them in the right order.

You need two threads, one that adds jobs and one that takes the results:

1. Derive a class from `OrderedJob`. Its `run()` does the work and must not throw exceptions.
2. In the first thread, call `submit()` for each job, and then `close()`.
3. In the second thread, call `take()` until it returns a null pointer.

The pool holds at most `capacity` jobs, including finished ones that nobody has taken yet.  
If it is full, `submit()` waits. This limits the memory for the results.  
Choose a capacity that is larger than the number of threads.

If an error occurs, call `abort()`. Then `submit()` and `take()` stop waiting and fail.
