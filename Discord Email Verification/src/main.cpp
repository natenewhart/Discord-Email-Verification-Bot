// Nate Newhart - main.cpp

#include <print> // TODO: remove all print includes in whole file and prinlns
#include <iostream>
#include <format>

#include "Exceptions.h"
#include "VerifierBot.h"
#include "EnvLoader.h"

// TODO: timed removal of submissions, after least most submission set a 30 minute timer and after its over remove all submissions

int BotMain()
{
    if (!Env::load(".env"))
    {
        std::cerr
            << "ERROR: Failed to load the .env file.\n"
            << "The bot needs a file named \".env\" in the same folder as the .exe.\n";
        return -1;
    }
    try
    {
        VerifierBot bot;
        bot.Start();
    }
    catch (...)
    {
        std::cerr << "Startup failed: " << Exceptions::describe() << '\n';
        return -1;
    }

    return 0;
}

int main()
{
	return BotMain();
}