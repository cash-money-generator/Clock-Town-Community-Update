The server for "Automatic" in the Multiplayer mod. One small program on Cloudflare's free plan.

You only need this to run your own. Everyone who plays together fills in its address under
"Server For Automatic" in the settings of the mod.

1. Make a free account on cloudflare.com, and install Node.js.
2. In this folder:  npx wrangler deploy
3. It asks you to log in, puts the server online, and shows its address, like
   play.something.workers.dev. Fill that in without https://.

It stores nothing. A room exists only for as long as someone is in it.
