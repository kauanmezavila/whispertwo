#ifndef PLAYER_H
#define PLAYER_H

#include "raylib.h"

typedef struct {
    Camera3D camera;
    float speed;
    float eyeHeight;
    Vector2 velocity;
    float verticalVelocity;
    bool grounded;
    bool sprinting;
} Player;

void PlayerInit(Player *player);
void PlayerUpdate(Player *player);

#endif
