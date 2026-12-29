// Nate Newhart - main.cpp

#include <print>
#include <cstdio>

#include "Exceptions.h"
#include "VerifierBot.h"
#include "EnvLoader.h"

// TODO: timed removal of submissions, after least most submission set a 30 minute timer and after its over remove all submissions

int BotMain()
{
    if (!Env::load(".env"))
    {
        std::println(stderr, "ERROR: Failed to load the .env file.\nThe bot needs a file named \".env\" in the same folder as the .exe.");
        return -1;
    }
    try
    {
        VerifierBot bot;
        bot.Start();
    }
    catch (...)
    {
        std::println(stderr, "Startup failed: {}", Exceptions::describe());
        return -1;
    }

    return 0;
}

int main()
{
	return BotMain();
}