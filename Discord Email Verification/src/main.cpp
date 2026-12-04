// Nate Newhart - main.cpp

#include <print> // TODO: remove all print includes in whole file and prinlns
#include <iostream>
#include <format>

#include "VerifierBot.h"
#include "EnvLoader.h"

// TODO: timed removal of submissions, after least most submission set a 30 minute timer and after its over remove all submissions

int BotMain()
{
	if (!Env::load()) return -1;

    VerifierBot bot;

    bot.Start();
    return 0;
}

int main()
{
	return BotMain();
}