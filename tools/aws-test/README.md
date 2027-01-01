# Testing a packaged build on an AWS RTX server

`run.py` starts one `g7e.2xlarge` Spot server in London, runs these scripts on it, and deletes it. It was used on 1 January 2027 for
test 5: 24 minutes, about $1. **Agree the cost with the owner before every run.**

The server has no incoming connections. It fetches commands from private S3 storage through links that last three hours, and returns
results the same way. Links and keys are never printed. NVIDIA's gaming driver comes from AWS's own copy, under NVIDIA's licence.

1. `python run.py dry` checks the request and creates nothing.
2. `python run.py launch`, then at once, in the background, `python run.py guard` (deletes the server after 103 minutes).
3. `python run.py cmd 1-download-build.ps1 60`, then each numbered script in turn. The number at the end is how many seconds to wait
   for its output; `python run.py out <n> <seconds>` waits longer. Step 2 restarts the server: wait about 40 seconds before step 3.
4. **Check step 1 prints a deadline and `Ready`.** That is the server's own 95-minute shut-off. If it prints nothing within about three
   minutes, run `python run.py kill`.
5. Step 6 waits for the game to close, then uploads the pictures as file 5: `python run.py get 5 results.zip`.
6. `python run.py kill`, then `python run.py state` until it says `terminated`.

Change the release name in step 1 for a new build. The server, driver and network ids in `run.py` and step 2 are from January 2027, so
check them first. The numbered files were tidied after that run: steps 4 and 5 have not been run in exactly this form.
Don't join `get` and `kill` in one command: a failed download then deletes the server with the results on it, as happened once.
