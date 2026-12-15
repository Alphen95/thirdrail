#include <iostream>
#include <iomanip>
#include <fstream>
#include "version.h"

#include <vector>
#include <map>
#include <string>
#include <algorithm>
#include <cmath>
#include <limits>
#include <cfloat>
#include <tuple>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_mixer/SDL_mixer.h>

// Project ThirdRail (i really wanted to name this Pantograph, but due to the lack of caternary yeah)
// 85 percent stupidity, 10 percent DeekPeek, 5 percent oleg zaebal
// -Alphen Lachertov.

/* Various reminders for my demented ass:

tmap = Texture MAPping (xywh)

*/

using namespace std;

static Uint16 invTable[1537];  // 256 - fade_q8
static Uint32 addTable[1537];  // 178 * fade_q8
int tilesize = 32;

int sW = 1024, sH = 768;
int dispW = 640,dispD = 320;
int furthestDist = 7680*2;
int drawDist = 1920;
int frameW = dispW, frameH = 960;
int verbose = 0, showfps = 0, cpf = 1; //cycles per frame
const int tilemapW = 512, tilemapH = 512;

const Uint32 FLATS_COLORKEY = 0x0000FFFFu; // R=0x00, G=0xFF, B=0xFF
const Uint32 SFT_L_COLORKEY = 0x00FFFF00u; // R=0x00, G=0xFF, B=0xFF
const Uint32 SFT_R_COLORKEY = 0x00FF00FFu; // R=0x00, G=0xFF, B=0xFF

int netVoltage = 750; // trains will run on 750V DC


double posX;
double posY;
double oldX;
double oldY;
int    posZ;
double angle;
float baseVol = 0.15;

SDL_Window*   window = nullptr;
SDL_Renderer* render = nullptr;
MIX_Mixer*    mixer  = nullptr;



double dist(double dx, double dy) {
    return sqrt(dx*dx+dy*dy);
}

int sgn(double x) {
    if (x > 0) return 1;
    else if (x < 0) return -1;
    else return 0;
}

int modulo(double x, double y) {
    // because i fucking hate cpp and its math

    if (y == 0) return NAN;
    else return x - floor((double)x/y)*y;
}

struct point {
    int x = 0;
    int y = 0;
};

struct fpoint {
    float x = 0.0f;
    float y = 0.0f;
};

SDL_Surface* loadImage(string path) {
    SDL_Surface* img = IMG_Load(path.c_str());

    SDL_Surface* optimizedImg = SDL_ConvertSurface(img, SDL_PIXELFORMAT_XRGB8888);
    if (optimizedImg == NULL) {
        if (verbose) cout << "Failed to initialize image: " << SDL_GetError() << endl;
        SDL_DestroySurface(img);
        return nullptr;
    }

    SDL_DestroySurface(img);

    return optimizedImg;
}

SDL_Texture* loadTexture(SDL_Renderer* r, string path) {
    SDL_Surface* img = IMG_Load(path.c_str());

    SDL_SetSurfaceColorKey(img, true, 0x00FFFF);

    SDL_Surface* optimizedImg = SDL_ConvertSurface(img, SDL_PIXELFORMAT_XRGB8888);


    SDL_SetSurfaceColorKey(optimizedImg, true, 0x00FFFF);
    if (optimizedImg == NULL) {
        if (verbose) cout << "Failed to initialize image: " << SDL_GetError() << endl;
        SDL_DestroySurface(img);
        return nullptr;
    }

    SDL_Texture* imgTexture = SDL_CreateTextureFromSurface(r, optimizedImg);
    SDL_SetTextureScaleMode(imgTexture, SDL_SCALEMODE_PIXELART);

    SDL_DestroySurface(img);
    SDL_DestroySurface(optimizedImg);

    return imgTexture;
}

inline Uint32 getPixel(SDL_Surface* source, int x, int y) {
    const Uint32* pixels = (const Uint32*)source->pixels;
    const int pitch = source->pitch / sizeof(Uint32);
    return pixels[y * pitch + x];
}

static void initFadeTables() {
    for (int i = 0; i <= int(drawDist*0.7); ++i) {
        double m = i / (drawDist*0.7);
        if (m > 1.0) m = 1.0;
        m *= m;
        Uint16 fade = (Uint16)(m * 256.0 + 0.5);   // Q8
        invTable[i] = (Uint16)(256u - fade);
        addTable[i] = 178u * fade;
    }
}

inline Uint32 fadepixel(Uint32 color, int dist) {
    if (dist < 0)                 dist = 0;
    if (dist > int(drawDist*0.7)) dist = int(drawDist*0.7);

    Uint32 inv = invTable[dist];
    Uint32 add = addTable[dist];

    Uint32 r = (((color >> 16) & 0xFF) * inv + add) >> 8;
    Uint32 g = (((color >>  8) & 0xFF) * inv + add) >> 8;
    Uint32 b = (( color        & 0xFF) * inv + add) >> 8;

    return (r << 16) | (g << 8) | b;
}

struct line_definer {
    double point1[2];
    double point2[2];
    int zpos;
    int height;
    SDL_Rect tmap;
    bool tile;
    // здесь должен быть параметр, но мне его лень добавлять. fixme 1
};

struct sector {
    int fh;
    int fx = 0;
    int fy = 0;
    int ch;
    int cx = 0;
    int cy = 0;
};

struct bogey {
    double pos[2];
    double vec[2];
    int track;
    int mod = 1;

};

struct namedMapPath {
    string name;
    string wallTextureName;
    string floorTextureName;
    string skyboxTextureName;
    string path;
};

struct namedPath {
    string name;
    string path;
};

struct engineSound {
    int maxVelocity;
    int soundID;
};

struct objDefiner {
    string name;
    double pos[2] = {0.0, 0.0};
    double angle  = 0.0;
    int blocksize;
    int texpointer;
    vector<line_definer> points;

};

struct Route {
    string switchpattern;
    string name;
    Uint32 color = 0x00303030;
};

struct kmPos {
    int type;
    double baseRes;
    int maxRK;
};

struct rkPos {
    int conType; // 0 - series, 1 - paired parallel;
    double res;
    double field; // ACTIVE field percentage. 0 means no field and 1 means all field.
};

struct tkPos {
    double target;
    double rate;
};

struct uiObject {
    int    type; // none-lamp-switch-button-gauge // maybe someday string
    string con;  // consult the ATML reference for exact info
    int pos[2];      // on-screen position
    int texPos[2];   // position in texture file
    int texSize[2];  // size of the texture; used both for on-screen interactions
    int soundPtr[2]; // first for on, second for off
};

struct physDefiner {
    string name;

    int              kmLimits[2];
    vector<uiObject> kmGraphics;
    vector<kmPos>    kmMapouts;

    vector<rkPos>    rkMapouts;

    int              tkLimits[2];
    vector<uiObject> tkGraphics;
    vector<tkPos>    tkMapouts;

    vector<uiObject> uiObjects;

    vector<engineSound> engineSoundPrm;
    int                 squealSoundPtr = -1;
    int                 doorSoundPrm[3] = {-1, -1, -1};

    int textureID;

    double doorTime;
    int    doorFrames;

    int    mass; // mass in kilograms. any consist is dummy thicc and will weigh at the very least a kilo.
    double brakeCoef;
    int    perilCurrent;
    int    switchCurrent;

    double engineRes; // resistance in ohms
    double engineCst; // engine constant in volts*sec/rad
    double wheelRad;  // wheel radius in meters
    double reductor;  // engine to axle reductor. put this shi around 3-4 at most (70/19 fits 67% of the cases)

    double airFric;   // air friction coefficient. (around 20-ish is good for flat square brick thingmajig with 2-3 cars)

};

struct conDefiner {
    string name;
    int trainLen;
    int bogeyDiff;
    int bogeyAmt;
    string physParams;
    vector<string> carParams;

};

struct mapSignal {
    int id;
    int rot;
};

class Font {
public:
    map<string, point> valueMap;
    fpoint charSize;
    float indent;
    SDL_FRect srect, trect;
    string c;

    SDL_Texture* tex;

    void blit(SDL_Renderer* r, fpoint targ, string line, float scale = 1) {
        trect = {targ.x, targ.y, charSize.x*scale, charSize.y*scale};
        for (int i = 0; i < line.size(); i++) {
            c = line[i];
            srect = {valueMap[c].x, valueMap[c].y, charSize.x, charSize.y};

            SDL_RenderTexture(r, tex, &srect, &trect);
            trect.x += (charSize.x+indent)*scale;
        }

    }

    float len(string line, float scale = 1) {
        return line.size()*(charSize.x+indent)*scale;
    }
};

class Signal {

public:
    int type = -1; // -1 - disconnected, 0 - repeater, 1 - block, 2 - block-request
    int id;
    bool trip = false;
    bool block = false;
    int links[4][4]  = {0};

        // if block-request: in each sequence: [requester_state; block*3]. if requester == 0: ignore.
        // if repeater: only [0][0]

    void update(vector<Signal> &signals, vector<int> &requesters, vector<bool> &train_blocks) {
        int linked, cleared;

        if (type > -1) {
            block = train_blocks[id];
        }

        switch (type) {
        case 0:
            trip = block;
            break;

        case 1:
            trip = signals[links[0][0]].trip;
            break;

        case 2:
            trip = block || !(requesters[id] > 0);
            if (!trip) {
                int clearLines = 0;
                for (int st=0; st<4; st++) {
                    bool isClear = true;
                    if (links[st][0] != requesters[id]) isClear = false;

                    for (int i=1; i<4; i++) {
                        if (signals[links[st][i]].type == 2) {
                            if (!signals[links[st][i]].trip || signals[links[st][i]].block) isClear = false;
                        }
                        else if (signals[links[st][i]].trip) isClear = false;
                    }

                    clearLines += isClear;

                }
                trip = clearLines == 0;
            }
            break;

        default:
            break;
        }
    }
};

class Track {

public:
    double point1[2];
    double point2[2];

    double minpos[2];
    double maxpos[2];

    int link1[2];
    int link2[2];

    int link[2][2][2];
    bool stop;

    double vec[2];

    void calculate() {
        double dx, dy, dl;

        dy = point2[1]-point1[1];
        dx = point2[0]-point1[0];
        dl = sqrt(dx*dx+dy*dy);
        dx /= dl;
        dy /= dl;

        vec[0] = dx;
        vec[1] = dy;

        for (int i = 0; i < 2; i++) {
            if (point1[i] > point2[i]) {
                maxpos[i] = point1[i];
                minpos[i] = point2[i];
                link[1][i][0] = link1[0];
                link[1][i][1] = link1[1];
                link[0][i][0] = link2[0];
                link[0][i][1] = link2[1];
            }
            else {
                maxpos[i] = point2[i];
                minpos[i] = point1[i];
                link[1][i][0] = link2[0];
                link[1][i][1] = link2[1];
                link[0][i][0] = link1[0];
                link[0][i][1] = link1[1];
            }
        }
    }
};

class Linedef {

public:
    double point1[2];
    double point2[2];
    int zpos;
    int height;
    SDL_Rect tmap; // rect-ified texture as tiles now can be non-square (yippie)
    bool tile        = true; // tilemode
    bool transparent = false;
    bool twosided    = false;
    int signalled    = 0;
    int drawOffset   = 0;
    int texOffset    = 0;

    double line[3];
    double vec[2];
    double normangle;

    void quickinit(line_definer ld) {
        point1[0] = ld.point1[0]; point1[1] = ld.point1[1];
        point2[0] = ld.point2[0]; point2[1] = ld.point2[1];
        if (point1[0] == point2[0]) point1[0]+=0.1;
        if (point1[1] == point2[1]) point1[1]+=0.1;
        zpos = ld.zpos;
        height = ld.height;
        tmap = ld.tmap;
        tile = ld.tile;
    }

    void calculate() {
        double dx, dy, dl;

        dy = point2[1]-point1[1];
        dx = point2[0]-point1[0];
        dl = sqrt(dx*dx+dy*dy);
        dx /= dl;
        dy /= dl;

        line[0] = dy;
        line[1] = -dx;
        line[2] = -(dy*point1[0]-dx*point1[1]);

        vec[0] = dx;
        vec[1] = dy;

        normangle = atan2(dx, dy);
    }

};

class Object{

public:
    double posX, posY; // float coordinates
    int blockX, blockY; // block coordinates
    double angle; // angle
    double blocksize; // max amount of blocks in any direction that the object can occupy;
    double pDist = 1000;

    int textureID = -1;
    int link = -1;

    bool purged = true;

    vector<line_definer> point_definitions;
    vector<Linedef> lines;


    void init(objDefiner def) {
        textureID = def.texpointer;
        posX = def.pos[0]; posY = def.pos[1];
        angle = def.angle; blocksize = def.blocksize;
        point_definitions = def.points;
        purged = false;

        for (int i = 0; i<size(point_definitions); i++)
        {
            Linedef ld;
            ld.quickinit(point_definitions[i]);
            lines.push_back(ld);
        }

        update();
    }

    void purge() {
        textureID = -1;
        purged = true;
    }

    void update() {
        for (int i=0; i<size(point_definitions); i++)
        {
            // rotational matrix is applied to each of the coordinates and the position of the origin is added to them.
            lines[i].point1[0] = posX + (point_definitions[i].point1[0]*cos(angle) - point_definitions[i].point1[1]*sin(angle));
            lines[i].point1[1] = posY + (point_definitions[i].point1[0]*sin(angle) + point_definitions[i].point1[1]*cos(angle));
            lines[i].point2[0] = posX + (point_definitions[i].point2[0]*cos(angle) - point_definitions[i].point2[1]*sin(angle));
            lines[i].point2[1] = posY + (point_definitions[i].point2[0]*sin(angle) + point_definitions[i].point2[1]*cos(angle));

            lines[i].calculate();
            //lines[i].display();
        }

        blockX = posX / tilesize;
        blockY = posY / tilesize;
    }

};

class Consist {

public:
    int id = -1;

    int velocityVec = 0;
    int tractionVec = 0;
    double velocity = 0;

    double pressure = 0;

    bool diverge = false;
    bool canDrvie = true;

    bool requester = false;
    bool signalling = true;
    bool autodrive = false;
    bool overload = false;

    bool mains = false;
    bool compressor = false;

    int occupiedSignal = 0;
    int listenSignalF = 0;
    int listenSignalR = 0;
    int requestF = 0;
    int requestR = 0;
    int switchF = 0;
    int switchR = 0;

    int kmState  = 0;
    int tkState  = 0;
    int rkState  = 0;
    int rkTarget = 0;

    int autodriveInstruction = 0;
    int autodriveMaxSpeed = 150;
    double autodriveDistance = 0;
    double autodriveTimer = 0;
    double autodriveAccel = 0;

    double current = 0;
    double emf = 0;
    double acceleration = 0;
    double forceSum = 0;
    double voltage = 0;
    double resistance = 0;

    double doorL = 0;
    double doorR = 0;
    int doorLDir = 0;
    int doorRDir = 0;

    int currentESound = -1;
    int pDist = 4096;
    double dAng = 0; // delta angle

    int routeID   = 0;
    int routeID_r = 0;
    Route croute;

    physDefiner parameters;

    vector<int>     trackSequence;
    vector<bogey>   bogeys;
    vector<int>     objectLinks;
    vector<int>     uiStates;

    MIX_Track* engineCh;
    MIX_Track* doorCh;
    MIX_Track* doorLCh;
    MIX_Track* doorRCh;
    MIX_Track* clickCh;
    MIX_Track* squealCh;
    MIX_Mixer* mixerPtr;

    bool purged = true;

    void addTrain(vector<Object> &objects, objDefiner trainDef) {
        for (int i = 0; i < objects.size(); i++)
            if (objects[i].purged) {
                objectLinks.push_back(i);
                objects[i].init(trainDef);
                return;
            }
        objectLinks.push_back(objects.size());
        Object o;
        o.init(trainDef);
        objects.push_back(o);
    }

    void init(int sid, MIX_Mixer* mx, const vector<MIX_Audio*> sounds, const vector<Route> &routes) {
        // q: why so many channels?
        // a: i'm lazy.
        id = sid;

        croute = routes[routeID];

        mixerPtr = mx;
        engineCh = MIX_CreateTrack(mx);
        doorCh   = MIX_CreateTrack(mx);
        doorLCh  = MIX_CreateTrack(mx);
        doorRCh  = MIX_CreateTrack(mx);
        clickCh  = MIX_CreateTrack(mx);
        squealCh = MIX_CreateTrack(mx);

        MIX_SetTrackGain(clickCh, baseVol);

        if (parameters.doorSoundPrm[0] > -1) {
            MIX_SetTrackAudio(doorCh, sounds[parameters.doorSoundPrm[0]]);
            MIX_SetTrackGain(doorCh, 0.0f);
            MIX_PlayTrack(doorCh, 0);
            MIX_SetTrackLoops(doorCh, -1);
        }

        if (parameters.squealSoundPtr > -1) {
            MIX_SetTrackAudio(squealCh, sounds[parameters.squealSoundPtr]);
            MIX_SetTrackGain(squealCh, 0.0f);
            MIX_PlayTrack(squealCh, 0);
            MIX_SetTrackLoops(squealCh, -1);
        }

        purged = false;
    };

    void purge() {
        // - а может, бахнем?
        // - обязательно бахнем. и не раз. весь мир в труху... но потом.

        mixerPtr = nullptr;
        MIX_DestroyTrack(engineCh);
        MIX_DestroyTrack(doorCh);
        MIX_DestroyTrack(doorLCh);
        MIX_DestroyTrack(doorRCh);
        MIX_DestroyTrack(clickCh);
        MIX_DestroyTrack(squealCh);

        purged = true;
    }

    void update(double dT, vector<Object> &objects, const vector<Track> &tracks, const vector<Signal> &signals,
                const vector<mapSignal> &signalMap, const vector<MIX_Audio*> sounds, const vector<Route> &routes) {

        croute = routes[routeID];
        string c;
        c = croute.switchpattern[switchF];

        if (signalling) diverge = c != "0";

        double dl = velocity * dT * velocityVec;

        if (velocityVec != 0) {
            int side, i;
            int old = 1;
            int bX, bY;
            bool driveEnable = true;
            for (int j = 0; j < size(bogeys); j++) {
                if (velocityVec == 1) i = j;
                else i = size(bogeys) - 1 - j;

                bogeys[i].vec[0] = tracks[bogeys[i].track].vec[0];
                bogeys[i].vec[1] = tracks[bogeys[i].track].vec[1];

                if (fabs(bogeys[i].vec[0]) < 0.0001) bogeys[i].pos[0] = tracks[bogeys[i].track].point1[0];
                if (fabs(bogeys[i].vec[1]) < 0.0001) bogeys[i].pos[1] = tracks[bogeys[i].track].point1[1];

                if ((velocityVec == -1 && tracks[bogeys[i].track].stop && i == size(bogeys)-1 ) ||
                    (velocityVec ==  1 && tracks[bogeys[i].track].stop && i == 0)) driveEnable = false;

                if (j == 0 || j == 1 || j == size(bogeys)-1) {
                    bX = bogeys[i].pos[0]/tilesize; bY = bogeys[i].pos[1]/tilesize;

                    if (0 <= bX && bX <= tilemapW && 0 <= bY && bY <= tilemapH) {
                        mapSignal msig = signalMap[bX+bY*tilemapW];
                        Signal   sig = signals[signalMap[bX+bY*tilemapW].id];
                        if (msig.id != 0) {

                            if (msig.rot == 0 && dl * bogeys[i].vec[0] * bogeys[i].mod > 0 ||
                                msig.rot == 1 && dl * bogeys[i].vec[1] * bogeys[i].mod > 0 ||
                                msig.rot == 2 && dl * bogeys[i].vec[0] * bogeys[i].mod < 0 ||
                                msig.rot == 3 && dl * bogeys[i].vec[1] * bogeys[i].mod < 0
                                ) {
                                if (sig.type == 0 or sig.type == 2) {
                                    if (j == 1) {
                                            occupiedSignal = sig.id;
                                            //listenSignalF = 0; listenSignalR = 0;
                                            //requestF = 0; requestR = 0;
                                            //switchF = 0; switchR = 0;
                                            requester = false;
                                    }
                                    if (j == 0 && sig.trip && signalling) driveEnable = false;
                                }
                                else if (sig.type == 1) {
                                    if (j == 0 && sig.trip && signalling) driveEnable = false;
                                }
                                else if (sig.type == -2) {
                                    if (j == 0) {
                                        listenSignalF = sig.links[0][0];
                                        listenSignalR = sig.links[0][1];
                                        requestF = sig.links[0][2];
                                        requestR = sig.links[0][3];
                                        switchF = sig.links[1][2];
                                        switchR = sig.links[1][3];
                                        if (sig.links[2][0] > 0) {
                                            autodriveInstruction = sig.links[2][0];
                                            autodriveDistance    = sig.links[2][1];
                                            // speed can be altered w/o the need of distance and timers, yup
                                            autodriveTimer       = sig.links[2][3];
                                        }
                                        if (sig.links[2][2] > 0) autodriveMaxSpeed    = sig.links[2][2];
                                    }
                                }
                            }
                        }
                    }
                }

                if (canDrvie && driveEnable) {
                    bogeys[i].pos[0] += dl * bogeys[i].vec[0] * bogeys[i].mod;
                    bogeys[i].pos[1] += dl * bogeys[i].vec[1] * bogeys[i].mod;
                }

                int axis = 1;
                if (fabs(bogeys[i].vec[0]) > fabs(bogeys[i].vec[1])) axis = 0;

                side = -1;
                if (tracks[bogeys[i].track].minpos[axis] > bogeys[i].pos[axis]) side = 0;
                if (tracks[bogeys[i].track].maxpos[axis] < bogeys[i].pos[axis]) side = 1;

                if (side != -1) {
                    old = bogeys[i].track;
                    double oldVec[2] = { tracks[old].vec[0], tracks[old].vec[1] };
                    int oldMod = bogeys[i].mod;

                    if (i == 0 && velocityVec == 1) {
                        int temp = tracks[bogeys[i].track].link[side][axis][int(diverge)];
                        if (diverge && temp == 0) temp = tracks[bogeys[i].track].link[side][axis][0];
                        if (temp != 0) {
                            trackSequence.insert(trackSequence.begin(), temp);
                            bogeys[i].track = temp;
                        }
                        else driveEnable = false;
                    }
                    else if (i == size(bogeys)-1 && velocityVec == -1) {
                        int temp = tracks[bogeys[i].track].link[side][axis][int(diverge)];
                        if (diverge && temp == 0) temp = tracks[bogeys[i].track].link[side][axis][0];
                        if (temp != 0) {
                            trackSequence.push_back(temp);
                            bogeys[i].track = temp;
                        }
                        else driveEnable = false;

                    }
                    else {
                        if (size(trackSequence) > 1){
                            if (i == 0 && velocityVec == -1) {
                                bogeys[i].track = trackSequence[1];
                                trackSequence.erase(trackSequence.begin());
                            }
                            else if (i == size(bogeys)-1 && velocityVec == 1) {
                                bogeys[i].track = trackSequence[size(trackSequence)-2];
                                trackSequence.erase(trackSequence.end()-1);
                            }
                            else {
                                for (int j = 0; j < size(trackSequence); j++) {
                                    if (trackSequence[j] == bogeys[i].track) {
                                        //if (j-velocityVec < 0) cout << "weewoo";
                                        if (j-velocityVec > -1)
                                            bogeys[i].track = trackSequence[j-velocityVec];
                                        break;
                                    }
                                }
                            }
                        }
                        else cout << "Invalid travel" << endl;
                    }

                    double dot = oldMod * (oldVec[0]*tracks[bogeys[i].track].vec[0] + oldVec[1]*tracks[bogeys[i].track].vec[1]);
                    bogeys[i].mod = (dot >= 0) ? 1 : -1;
                }
            }
            canDrvie = driveEnable;
            if (canDrvie) autodriveDistance -= abs(dl);

        }
        if (velocity < 0.01) velocity = 0;

        if (velocity == 0 || parameters.engineSoundPrm.size() == 0) {
            MIX_StopTrack(engineCh, 0);
            currentESound = -1;
        }
        else {
            int last = 0;
            for (int i = 0; i < parameters.engineSoundPrm.size(); i++) {
                if (velocity < parameters.engineSoundPrm[i].maxVelocity) {
                    if (currentESound != i) {
                        currentESound = i;
                        MIX_SetTrackAudio(engineCh, sounds[parameters.engineSoundPrm[i].soundID]);
                        MIX_PlayTrack(engineCh, 0);
                    }
                    break;
                }
                last = parameters.engineSoundPrm[i].maxVelocity;
            }
            double pitch;
            pitch = (velocity)/(parameters.engineSoundPrm[currentESound].maxVelocity);
            MIX_SetTrackFrequencyRatio(engineCh, float(pitch));
            MIX_SetTrackLoops(engineCh, -1);
        }

        pDist = objects[objectLinks[0]].pDist;
        dAng = 0;
        double old;
        for (int i = 0; i < objectLinks.size(); i++) {
            Object* obj = &objects[objectLinks[i]];
            obj->link = id;
            obj->purged = false;
            obj->posX = (bogeys[i*2].pos[0] + bogeys[i*2+1].pos[0])/2.0;
            obj->posY = (bogeys[i*2].pos[1] + bogeys[i*2+1].pos[1])/2.0;
            old = obj->angle;
            obj->angle = atan2( (bogeys[i*2+1].pos[0] - bogeys[i*2].pos[0]),
                                     -(bogeys[i*2+1].pos[1] - bogeys[i*2].pos[1]));
            if (i > 0) {
                obj->angle += 3.1415;
                obj->lines[1].drawOffset = int(parameters.doorFrames*doorL/parameters.doorTime);
                obj->lines[0].drawOffset = int(parameters.doorFrames*doorR/parameters.doorTime);
            } else {
                obj->lines[0].drawOffset = int(parameters.doorFrames*doorL/parameters.doorTime);
                obj->lines[1].drawOffset = int(parameters.doorFrames*doorR/parameters.doorTime);
            }

            if (obj->pDist < pDist) pDist = obj->pDist;
            if (fabs(obj->angle-old) > dAng) dAng = fabs(obj->angle-old);

            //cout << objects[i].posX << " " << objects[i].posY << endl;
        }

        if (velocity == 0) velocityVec = 0;
        if (velocityVec == 0) velocityVec = tractionVec;

    }

    void physTick(double dT, const vector<Signal> &signals, const vector<MIX_Audio*> sounds) {
        // 1 m/s = 3.6 km/h = 8 px/s (for calculations, 0.45)
        // 2 km/h = 5 px/s (for display, 0.4)

        doorL += dT*doorLDir;
        if (doorL < 0) {
            doorLDir = 0; doorL = 0;
            if (parameters.doorSoundPrm[2] > -1) {
                MIX_SetTrackAudio(doorLCh, sounds[parameters.doorSoundPrm[2]]);
                MIX_PlayTrack(doorLCh, 0);
            }
        }
        if (doorL > parameters.doorTime) {
            doorLDir = 0;
            doorL = parameters.doorTime;
            if (parameters.doorSoundPrm[1] > -1) {
                MIX_SetTrackAudio(doorLCh, sounds[parameters.doorSoundPrm[1]]);
                MIX_PlayTrack(doorLCh, 0);
            }
        }

        doorR += dT*doorRDir;
        if (doorR < 0) { doorRDir = 0; doorR = 0;
            if (parameters.doorSoundPrm[2] > -1) {
                MIX_SetTrackAudio(doorRCh, sounds[parameters.doorSoundPrm[2]]);
                MIX_PlayTrack(doorRCh, 0);
            }
        }
        if (doorR > parameters.doorTime) {
            doorRDir = 0; doorR = parameters.doorTime;
            if (parameters.doorSoundPrm[1] > -1) {
                MIX_SetTrackAudio(doorRCh, sounds[parameters.doorSoundPrm[1]]);
                MIX_PlayTrack(doorRCh, 0);
            }
        }

        float vol = 0.0;
        if (pDist < 3072) vol = baseVol*min(1.0d, 60.0/(pDist+1));
        MIX_SetTrackGain(engineCh, vol);
        MIX_SetTrackGain(doorLCh, vol);
        MIX_SetTrackGain(doorRCh, vol);
        MIX_SetTrackGain(squealCh, vol*clamp(dAng/0.01, 0.0d, 1.0d));
        if (doorLDir != 0 || doorRDir != 0) MIX_SetTrackGain(doorCh, vol);
        else MIX_SetTrackGain(doorCh, 0.0f);


        mains = false;
        compressor = false;
        signalling = false;
        autodrive = false;


        for (int i = 0; i < parameters.uiObjects.size(); i++) {
            if (uiStates[i] && (parameters.uiObjects[i].type == 2 || parameters.uiObjects[i].type == 3)) {
                uiObject* obj = &parameters.uiObjects[i];
                if (false) cout << "what the fuck did you even do broski :sob:" << endl;
                else if (obj->con=="__gv") mains = true;
                else if (obj->con=="__mk") compressor = true;
                else if (obj->con=="_sig") signalling = true;
                else if (obj->con=="__ad") autodrive = true;
                else if (obj->con=="_vrp" && kmState == 0) overload = false;

                else if (obj->con=="_odl") {
                    if      (tractionVec > 0 && doorL < parameters.doorTime) doorLDir = 1;
                    else if (tractionVec < 0 && doorR < parameters.doorTime) doorRDir = 1;
                }
                else if (obj->con=="_odp") {
                    if      (tractionVec < 0 && doorL < parameters.doorTime) doorLDir = 1;
                    else if (tractionVec > 0 && doorR < parameters.doorTime) doorRDir = 1;
                }
                else if (obj->con=="_vkd") {
                    if (doorL > 0) doorLDir = -1;
                    if (doorR > 0) doorRDir = -1;
                }
            }
        }

        forceSum = 0;
        emf = velocity*parameters.reductor*parameters.engineCst/parameters.wheelRad/8;

        if (kmState != 0 && !overload)
            rkTarget = parameters.kmMapouts[parameters.kmLimits[0]+kmState].maxRK;
        else {
            rkState  = 0;
            rkTarget = 0;
        }

        if (rkTarget > rkState && current < parameters.switchCurrent && !overload && mains) {
                rkState += 1;
        }

        if (rkState > 0 && !overload && mains) {
            if (parameters.kmMapouts[parameters.kmLimits[0]+kmState].type == 0) voltage = netVoltage;
            else voltage = 0;

            resistance = parameters.kmMapouts[parameters.kmLimits[0]+kmState].baseRes + parameters.rkMapouts[rkState].res;
            emf *= parameters.rkMapouts[rkState].field;

            if (parameters.rkMapouts[rkState].conType == 0)
                 current = (voltage - emf*4)/(resistance + parameters.engineRes*4);
            else current = (voltage - emf*2)/(resistance + parameters.engineRes);

            if (voltage != 0 && current < 0) current = 0;
        }
        else {
            current = 0;
        }
        if (current > parameters.perilCurrent) overload = true;

        if (parameters.tkMapouts[parameters.tkLimits[0]+tkState].target >= 0) {
            double diff = parameters.tkMapouts[parameters.tkLimits[0]+tkState].target - pressure;
            if (diff < 0 || (mains && compressor)) {
                if (fabs(diff) < parameters.tkMapouts[parameters.tkLimits[0]+tkState].rate*dT)
                    pressure  = parameters.tkMapouts[parameters.tkLimits[0]+tkState].target;
                else
                    pressure += parameters.tkMapouts[parameters.tkLimits[0]+tkState].rate*dT*sgn(diff);
            }
        }



        forceSum += 4*current*parameters.reductor*parameters.engineCst*parameters.rkMapouts[rkState].field/parameters.wheelRad;
        forceSum -= pressure*parameters.brakeCoef*10000;
        forceSum -= velocity*velocity*parameters.airFric/64;

        acceleration = 8*forceSum/parameters.mass;

        if (autodrive && signalling && mains && compressor) {

            if (velocity < autodriveMaxSpeed && canDrvie) autodriveAccel = 6;

            if (autodriveInstruction/10 == 2) {
                if (signals[listenSignalF].trip && autodriveDistance > 0)
                    autodriveAccel = -velocity*velocity/2.0/autodriveDistance;
            }

            if (autodriveInstruction/10 == 1) {
                autodriveAccel = -velocity*velocity/2.0/autodriveDistance;

                if (autodriveDistance < 1 && autodriveInstruction > 14) {
                    autodriveInstruction -= 5;
                    switchCab();
                }

                if (autodriveDistance < 1 && autodriveTimer > parameters.doorTime+1) {
                    if (autodriveInstruction%10 == 1)
                        if      (tractionVec > 0 && doorL < parameters.doorTime) doorLDir = 1;
                        else if (tractionVec < 0 && doorR < parameters.doorTime) doorRDir = 1;
                    if (autodriveInstruction%10 == 2)
                        if      (tractionVec < 0 && doorL < parameters.doorTime) doorLDir = 1;
                        else if (tractionVec > 0 && doorR < parameters.doorTime) doorRDir = 1;
                }

                if (autodriveDistance < 1 && autodriveTimer > 0)
                    if (autodriveTimer > parameters.doorTime+1.5 || !signals[listenSignalF].trip) autodriveTimer -= dT;

                if (autodriveTimer <= parameters.doorTime+1) {
                    if (doorL > 0) doorLDir = -1;
                    if (doorR > 0) doorRDir = -1;
                }

                if (autodriveTimer <= 0 && !signals[listenSignalF].trip) {
                    autodriveInstruction = 0;
                }

            }

            if (autodriveDistance < 1 && autodriveInstruction != 0 && requestF > 0) requester = true;

            velocity += dT*autodriveAccel;
            if (velocity < 0) velocity = 0;
            if (velocity > autodriveMaxSpeed) velocity = autodriveMaxSpeed;

        }
        else {
            velocity += dT*acceleration;
            if (velocity < 0  ) velocity = 0;
        }

    }

    void switchCab() {
        int temp = listenSignalF;
        listenSignalF = listenSignalR;
        listenSignalR = temp;

        temp = requestF;
        requestF = requestR;
        requestR = temp;

        swap(switchF, switchR);
        swap(routeID, routeID_r);

        velocity = 0;

        if  (tractionVec == -1) tractionVec = 1;
        else tractionVec = -1;
    }

};

struct slice
{
    double dist;
    int texID;
    int zpos;
    int height;
    bool draw;
    bool transparent;
    bool twosided;
    SDL_Rect source;
    int link;
};

bool slice_comp(const slice &a, const slice &b)
{
    return -a.dist < -b.dist;
}

tuple<double, double> intersect(double line1[3], double line2[3], double point1[2], double point2[2], int tX, int tY)
{
    double a1 = line1[0], b1 = line1[1], c1 = line1[2];
    double a2 = line2[0], b2 = line2[1], c2 = line2[2];

    double det = a1*b2 - b1*a2; // i don't remember the name of the method, but you can search it up on google

    if (det != 0)
    {
        double cx = (-c1*b2+c2*b1)/det;
        double cy = (-a1*c2+a2*c1)/det;
        // << " " <<
        if (tilesize*tX-4 < cx && cx < tilesize*tX+tilesize+4 &&
            tilesize*tY-4 < cy && cy < tilesize*tY+tilesize+4 &&
            min(point1[0],point2[0])-0.1 <= cx &&
            max(point1[0],point2[0])+0.1 >= cx &&
            min(point1[1],point2[1])-0.1 <= cy &&
            max(point1[1],point2[1])+0.1 >= cy)
            {
                return {cx, cy};
            }
        else return {NAN, NAN};
    }
    else return {NAN, NAN};
}

bool collide(double a1, double b1, double c1, double line2[3], double point11[2], double point12[2],  double point21[2], double point22[2])
{
    double a2 = line2[0], b2 = line2[1], c2 = line2[2];

    double det = a1*b2 - b1*a2; // i don't remember the name of the method, but you can search it up on google

    if (det != 0)
    {
        double cx = (-c1*b2+c2*b1)/det;
        double cy = (-a1*c2+a2*c1)/det;
        // << " " <<
        if (min(point11[0],point12[0])-0.1 <= cx &&
            max(point11[0],point12[0])+0.1 >= cx &&
            min(point11[1],point12[1])-0.1 <= cy &&
            max(point11[1],point12[1])+0.1 >= cy &&
            min(point21[0],point22[0])-0.1 <= cx &&
            max(point21[0],point22[0])+0.1 >= cx &&
            min(point21[1],point22[1])-0.1 <= cy &&
            max(point21[1],point22[1])+0.1 >= cy)
            {
                return 1;
            }
        else return 0;
    }
    else return 0;
}

int main(int argc, char* argv[])
{
    string sessionFile = "default.atml", packListFile = "packlist.atml";
    //string worldFile = "world.amf", consistFile = "world.acf", trainParameters = "physinfo.atml";
    if (argc > 1) {
        sessionFile = argv[1];
    }

    ifstream session, packList;
    session.open(sessionFile);
    if (!session.is_open()) {
        cout << "Could not locate " << sessionFile << " (session file).";
        cin.get();
        return 1;
    }
    packList.open(packListFile);
    if (!packList.is_open()) {
        cout << "Could not locate " << packListFile << " (packlist file).";
        cin.get();
        return 1;
    }

    cout << "Project ThirdRail build " << AutoVersion::BUILD << endl;
    cout << "Session file and packlist file found." << endl;

    for (int i=0; i < 1; i++) {
        ifstream configfile("config.txt");
        string param;
        int value;
        while (configfile >> param >> value) {
            if (param == "verbose") verbose = value > 0;
            if (param == "fps") showfps = value > 0;
            if (param == "sw" && value > 0) sW = value;
            if (param == "sh" && value > 0) sH = value;
            if (param == "mdist" && value > 64) drawDist = value;
            if (param == "vol") baseVol = value / 100.0;
            if (param == "rscale" && value > 0) {
                double scale = value / 100.0;
                dispW = 640*scale;
                dispD = dispW/2.0;
                frameW = dispW;
                frameH = 960*scale;
                furthestDist = 7680*(frameH/480.0);
            }
            if (param == "cpf" && value > 0) cpf = value;
        }
    }

    SDL_Init(SDL_INIT_VIDEO);
    string build;
    build = "ThirdRail b"+to_string(AutoVersion::BUILD);
    window = SDL_CreateWindow(
        build.c_str(), sW, sH,
        0
    );

    render = SDL_CreateRenderer(window, nullptr);

    SDL_SetRenderVSync(render, 1);

    MIX_Init();
    mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);

    SDL_Event e;

    SDL_Surface* flats      = nullptr;
    SDL_Surface* skybox     = nullptr;
    SDL_Texture* spritesTex = nullptr;

    SDL_Texture* uiTex      = loadTexture(render, "ui.png");

    initFadeTables();

    map<string, string>  texturePaths;
    vector<namedMapPath> mapPaths;
    vector<SDL_Texture*> priborTextures;
    vector<SDL_Surface*> surfaces(1);
    vector<MIX_Audio*>   sounds;

    surfaces.push_back(nullptr);

    //setlocale(LC_ALL, "Russian");

    double scale = sH/384.0;
    double posX = -16+11*tilesize;
    double posY = -16+76*tilesize;
    int posZ = 32;
    double angle = 0.0;

    bool quit = false;
    bool routeSel = false;
    bool lockMouse = true;

    bool mouseClick = false;
    bool mouseHeld = false;
    float mouseX, mouseY;

    int speed = 128;
    int last_dir = 1;

    float dT = 10;
    int driving = -1;
    int km = 0;

    unsigned long int last_time = 0, current_time;

    int signalAmt = 1024;
    SDL_FRect srcRect, dstRect;

    vector<Linedef> lines;
    vector<Object>  objects;
    vector<int>     objectsPurged;
    vector<Track>   tracks;
    vector<Consist> consists;
    vector<Signal>  signals(signalAmt);
    vector<int>     requesters(signalAmt);
    vector<bool>    blockOccupation(signalAmt);
    vector<Route>   routes;

    tracks.push_back(Track {});
    signals.push_back(Signal {});
    blockOccupation.push_back(false);

    vector<vector<int>>  tilemap(tilemapW*tilemapH, vector<int>());
    vector<sector>       sectors(tilemapW*tilemapH);
    vector<mapSignal>    signalMap(tilemapW*tilemapH);

    vector<objDefiner> car_presets;
    map<string, physDefiner> phys_info;
    vector<conDefiner> consist_info;

    Font fpsFont;
    fpsFont.charSize = {5, 8};
    fpsFont.indent   = 0;
    fpsFont.tex      = uiTex;
    for (int i = 0; i < 10; i ++) fpsFont.valueMap[to_string(i)] = {16+5*i, 0};

    Font defFont;
    defFont.charSize = {15, 21};
    defFont.indent   = 3;
    defFont.tex      = uiTex;
    for (int localizer = 0; localizer < 1; localizer++) {
        string a = "abcdefghijklmnopqrstuvwxyz-_  8901234567", b;
        for (int i = 0; i < 8; i ++)
            for (int j = 0; j < 5; j++) {
                b = a[i+j*8];
                defFont.valueMap[b] = {0+18*i, 32+24*j};
            }

    }

    for (int arbuz = 0; arbuz < 1; arbuz++) {
        //packload routine
        ifstream packInfo, packFile;
        string delimiter, generalPath, filepath, buffer, packname;
        while (packList >> delimiter >> generalPath) {
            if (delimiter == "[pack]") {
                packInfo.open(generalPath + "info.atml");
                if (!packInfo.is_open()) {
                    cout << "Cannot open " << generalPath <<"info.atml; Check file validity." << endl;
                    continue;
                }
                packInfo >> delimiter;
                if (delimiter != "[name]") {
                    cout << "Cannot open " << generalPath <<"info.atml; Check file validity." << endl;
                    continue;
                }
                packInfo >> packname;
                cout << "Opened "<< packname << "." << endl;

                int baseLivOffset = surfaces.size();

                while (packInfo >> delimiter >> filepath) {
                    if      (delimiter == "[texture]") {
                        packInfo >> buffer;
                        texturePaths[packname+"|"+buffer] = generalPath+filepath;

                        cout << "Added " << packname+"|"+buffer << " to texture list." << endl;
                    }
                    else if      (delimiter == "[lTexture]") {
                        surfaces.push_back(loadImage(generalPath+filepath));
                        packInfo >> buffer;

                        cout << "Added " << generalPath+filepath << " to livery textures." << endl;
                    }
                    else if (delimiter == "[map]") {
                        namedMapPath mapP;
                        mapP.path = generalPath+filepath;
                        packInfo >> mapP.name >> mapP.wallTextureName >> mapP.floorTextureName >> mapP.skyboxTextureName;
                        mapP.wallTextureName   = packname+"|"+mapP.wallTextureName;
                        mapP.floorTextureName  = packname+"|"+mapP.floorTextureName;
                        mapP.skyboxTextureName = packname+"|"+mapP.skyboxTextureName;
                        mapPaths.push_back(mapP);

                        cout << "Added " << mapP.name << " to map list." << endl;
                    }
                    else if (delimiter == "[data]") {
                        ifstream physfile;
                        physfile.open(generalPath+filepath);

                        if (!physfile.is_open()) {
                            cout << "Cannot open " << generalPath+filepath <<"; Check file validity." << endl;
                        }

                        physDefiner  definer;
                        line_definer carLine;
                        objDefiner   carDef;
                        conDefiner   conDef;
                        uiObject     objDef;
                        kmPos        kmDef;
                        tkPos        tkDef;
                        rkPos        rkDef;
                        engineSound  eSDef;
                        int counter, sw;

                        int baseTexOffset = priborTextures.size();
                        int baseSndOffset = sounds.size();

                        while (physfile >> delimiter) {
                            if      (delimiter == "[texture]" ) {
                                physfile >> sw >> filepath;
                                priborTextures.push_back(loadTexture(render, generalPath+filepath));
                            }
                            else if (delimiter == "[sound]" ) {
                                physfile >> sw >> filepath;
                                sounds.push_back(MIX_LoadAudio(mixer, (generalPath+filepath).c_str(), false));
                            }
                            else if (delimiter == "[param]" ) {
                                definer = {};
                                physfile >> definer.name;
                                definer.name = packname + "|" + definer.name;
                                physfile >> definer.textureID;
                                definer.textureID += baseTexOffset;
                            }
                            else if (delimiter == "[/param]") {
                                cout << "Added " << definer.name << " (parameter block)" << endl;
                                phys_info[definer.name] = definer;
                            }
                            else if (delimiter == "[engine]") {
                                physfile >> counter;
                                for (int i = 0; i < counter; i++) {
                                    physfile >> eSDef.maxVelocity >> eSDef.soundID;
                                    eSDef.soundID += baseSndOffset;
                                    definer.engineSoundPrm.push_back(eSDef);
                                }
                            }
                            else if (delimiter == "[doors]") {
                                physfile >> definer.doorSoundPrm[0] >> definer.doorSoundPrm[1] >> definer.doorSoundPrm[2];
                            }
                            else if (delimiter == "[squeal]") {
                                physfile >> definer.squealSoundPtr;
                            }
                            else if (delimiter == "[km]") {
                                physfile >> definer.kmLimits[0] >> definer.kmLimits[1];
                                for (int i = 0; i < definer.kmLimits[0]+definer.kmLimits[1]+1; i++) {
                                    objDef.type = 0; objDef.con = "";
                                    physfile >> objDef.pos[0]     >> objDef.pos[1];
                                    physfile >> objDef.texPos[0]  >> objDef.texPos[1];
                                    physfile >> objDef.texSize[0] >> objDef.texSize[1];
                                    definer.kmGraphics.push_back(objDef);
                                }
                                for (int i = 0; i < definer.kmLimits[0]+definer.kmLimits[1]+1; i++) {
                                    physfile >> kmDef.type >> kmDef.baseRes >> kmDef.maxRK;
                                    definer.kmMapouts.push_back(kmDef);
                                }
                            }
                            else if (delimiter == "[tk]") {

                                physfile >> definer.tkLimits[0] >> definer.tkLimits[1];
                                for (int i = 0; i < definer.tkLimits[0]+definer.tkLimits[1]+1; i++) {
                                    objDef.type = 0; objDef.con = "";
                                    physfile >> objDef.pos[0]     >> objDef.pos[1];
                                    physfile >> objDef.texPos[0]  >> objDef.texPos[1];
                                    physfile >> objDef.texSize[0] >> objDef.texSize[1];
                                    definer.tkGraphics.push_back(objDef);
                                }
                                for (int i = 0; i < definer.tkLimits[0]+definer.tkLimits[1]+1; i++) {
                                    physfile >> tkDef.target >> tkDef.rate;
                                    definer.tkMapouts.push_back(tkDef);
                                }
                            }
                            else if (delimiter == "[rk]") {
                                physfile >> counter;
                                for (int i = 0; i < counter+1; i++) {
                                    physfile >> rkDef.conType >> rkDef.res >> rkDef.field;
                                    definer.rkMapouts.push_back(rkDef);
                                }
                            }
                            else if (delimiter == "[ui]") {
                                while (true) {
                                    physfile >> objDef.type;
                                    if (objDef.type == -1) break;
                                    physfile >> objDef.con;
                                    physfile >> objDef.pos[0]      >> objDef.pos[1];
                                    physfile >> objDef.texPos[0]   >> objDef.texPos[1];
                                    physfile >> objDef.texSize[0]  >> objDef.texSize[1];
                                    physfile >> objDef.soundPtr[0] >> objDef.soundPtr[1];
                                    definer.uiObjects.push_back(objDef);
                                }
                            }
                            else if (delimiter == "[phys]") {
                                physfile >> definer.doorTime >> definer.doorFrames;
                                physfile >> definer.mass >> definer.brakeCoef >> definer.perilCurrent >> definer.switchCurrent;
                                physfile >> definer.engineRes >> definer.engineCst >> definer.wheelRad >> definer.reductor;
                                physfile >> definer.airFric;
                            }

                            else if (delimiter == "[car]") {
                                carDef = {};
                                physfile >> carDef.name;
                                physfile >> carDef.texpointer;
                                carDef.texpointer += baseLivOffset;
                                carDef.name = packname + "|" + carDef.name;
                                physfile >> carDef.blocksize;
                                physfile >> counter;
                                for (int i = 0; i < counter; i++) {
                                    carLine.zpos = 0;
                                    physfile >> carLine.point1[0] >> carLine.point1[1] >> carLine.point2[0] >> carLine.point2[1];
                                    physfile >> carLine.tmap.x    >> carLine.tmap.y    >> carLine.tmap.w    >> carLine.tmap.h;
                                    physfile >> carLine.height >> carLine.tile;
                                    carDef.points.push_back(carLine);
                                }
                            }
                            else if (delimiter == "[/car]") {
                                cout << "Added " << carDef.name << " (traincar)" << endl;
                                car_presets.push_back(carDef);
                            }
                            else if (delimiter == "[consist]") {
                                conDef = {};
                                physfile >> conDef.name;
                                conDef.name = packname + "|" + conDef.name;
                                physfile >> conDef.trainLen;
                                physfile >> conDef.bogeyDiff;
                                physfile >> conDef.physParams;
                                physfile >> counter;
                                conDef.bogeyAmt = counter*2;
                                for (int i = 0; i < counter; i++) {
                                    physfile >> delimiter;
                                    conDef.carParams.push_back(delimiter);
                                }
                            }
                            else if (delimiter == "[/consist]") {
                                cout << "Added " << conDef.name << " (consist)" << endl;
                                consist_info.push_back(conDef);
                            }
                        }
                        physfile.close();
                    }
                }
                packInfo.close();
            }
        }
        packList.close();

        cout << "Pack loading finished. Loaded:" << endl;
        cout << mapPaths.size() << " map pointers" << endl;
        cout << texturePaths.size() << " texture pointers" << endl;
        cout << sounds.size() << " sounds" << endl;
        cout << priborTextures.size() << " pribor textures" << endl;
        cout << phys_info.size() << " physics presets" << endl;
        cout << consist_info.size() << " consist presets" << endl;
        cout << car_presets.size() << " train presets" << endl;
        cout << endl << "Loading session..." << endl;

        while (session >> delimiter) {
            string mapname, fileDelitimiter, worldFile = "";
            int trackID;
            if (delimiter == "[map]") {
                session >> mapname;

                for (int i = 0; i < mapPaths.size(); i++) {
                    if (mapPaths[i].name == mapname) {
                        worldFile = mapPaths[i].path;

                        surfaces[0] = loadImage(texturePaths[mapPaths[i].wallTextureName]);
                        spritesTex  = loadTexture(render, texturePaths[mapPaths[i].wallTextureName]);
                        flats       = loadImage(texturePaths[mapPaths[i].floorTextureName]);
                        skybox      = loadImage(texturePaths[mapPaths[i].skyboxTextureName]);
                    }
                }

                if(spritesTex == nullptr || surfaces[0] == nullptr || flats == nullptr || skybox == nullptr) {
                        cout << "Could not initialize textures." << endl;
                        cin.get();
                        return 1;
                }

                if (worldFile == "") {
                    cout << "Map file missing (" << worldFile <<")";
                    return 1;
                }

                ifstream worldfile(worldFile);

                if (!worldfile.is_open()) {
                    cout << "Could not open map file (" << worldFile <<")";
                    return 1;
                }

                worldfile >> fileDelitimiter;
                int lineid = 0;
                if (fileDelitimiter == "[amf_header]")
                {
                    while (worldfile >> fileDelitimiter)
                    {
                        if (fileDelitimiter == "[line]")
                        {
                            Linedef temp_ld;
                            int texX, texY, texW, texH;
                            int wrap, trans, twosided;
                            worldfile >> temp_ld.point1[0] >> temp_ld.point1[1];
                            worldfile >> temp_ld.point2[0] >> temp_ld.point2[1];

                            worldfile >> temp_ld.zpos >> temp_ld.height;

                            worldfile >> temp_ld.tmap.x >> temp_ld.tmap.y >> temp_ld.tmap.w >> temp_ld.tmap.h;

                            if (temp_ld.tmap.w == 0 || temp_ld.tmap.h == 0) {
                                cout << "Uninitialised textures at line " << lineid << endl;
                                return 1;
                            }

                            worldfile >> temp_ld.texOffset >> wrap >> trans >> twosided;
                            temp_ld.tile = wrap > 0;
                            temp_ld.transparent = trans > 0;
                            temp_ld.twosided = twosided > 0;

                            worldfile >> wrap;
                            temp_ld.signalled = wrap;

                            lineid++;

                            lines.push_back(temp_ld);

                            int i = size(lines)-1;

                            lines[i].calculate();

                            int stileX = lines[i].point1[0]/tilesize, stileY = lines[i].point1[1]/tilesize;
                            int etileX = lines[i].point2[0]/tilesize, etileY = lines[i].point2[1]/tilesize;
                            int cX = stileX, cY = stileY;
                            double currX = lines[i].point1[0], currY = lines[i].point1[1];

                            tilemap[etileX+etileY*tilemapW].push_back(i);

                            double minX = min(lines[i].point1[0], lines[i].point2[0]);
                            double maxX = max(lines[i].point1[0], lines[i].point2[0]);
                            double minY = min(lines[i].point1[1], lines[i].point2[1]);
                            double maxY = max(lines[i].point1[1], lines[i].point2[1]);

                            while ((cX != etileX || cY != etileY) && (
                                    minX-1 <= currX && currX <= maxX+1 &&
                                    minY-1 <= currY && currY <= maxY+1
                            ))
                            {
                                //cout << cX << " " << cY << endl;
                                tilemap[cX+cY*tilemapW].push_back(i);

                                double collideX = tilesize*cX;
                                if (lines[i].vec[0] > 0) collideX += tilesize;

                                double collideY = tilesize*cY;
                                if (lines[i].vec[1] > 0) collideY += tilesize;

                                if (lines[i].vec[0] == 0)
                                {
                                    currY = collideY;
                                    cY += sgn(lines[i].vec[1]);
                                }
                                else if (lines[i].vec[1] == 0)
                                {
                                    currX = collideX;
                                    cX += sgn(lines[i].vec[0]);
                                }
                                else
                                {
                                    double distX = abs((currX - collideX)/lines[i].vec[0]);
                                    double distY = abs((currY - collideY)/lines[i].vec[1]);

                                    if (distX < distY)
                                    {
                                        currX  = collideX;
                                        currY += distX*lines[i].vec[1];

                                        cX += sgn(lines[i].vec[0]);
                                    }
                                    else
                                    {
                                        currX += distY*lines[i].vec[0];
                                        currY  = collideY;

                                        cY += sgn(lines[i].vec[1]);
                                    }
                                }
                            }
                        }
                        if (fileDelitimiter == "[track]")
                        {
                            Track temp;
                            worldfile >> temp.point1[0] >> temp.point1[1];
                            worldfile >> temp.point2[0] >> temp.point2[1];
                            worldfile >> temp.link1[0] >> temp.link1[1];
                            worldfile >> temp.link2[0] >> temp.link2[1];
                            worldfile >> temp.stop;

                            temp.calculate();
                            tracks.push_back(temp);
                        }

                        if (fileDelitimiter == "[tiles]")
                        {
                            int wx, wy, fh, fx, fy, ch, cx, cy;
                            while (true) {
                                worldfile >> wx >> wy >> fh >> fx >> fy >> ch >> cx >> cy;
                                if (wx < 0 || wy < 0) break;

                                if (0 <= wx && wx < tilemapW && 0 <= wy && wy <= tilemapH) {
                                    sectors[wx+wy*tilemapW] = {fh, fx, fy, ch, cx, cy};
                                }
                            }
                        }

                        if (fileDelitimiter == "[signals]")
                        {
                            int id, p1, p2, p3, p4;
                            while (true) {
                                worldfile >> p1 >> p2 >> id >> p3 >> p4;
                                if (p1 < 0 || p2 < 0) break;

                                signalMap[p1+p2*tilemapW].id  = id;
                                signalMap[p1+p2*tilemapW].rot = p4;

                                signals[id].id = id;
                                signals[id].type = p3;

                                for (int i=0; i<4; i++) {
                                    worldfile >> p1 >> p2 >> p3 >> p4;
                                    signals[id].links[i][0] = p1; signals[id].links[i][1] = p2;
                                    signals[id].links[i][2] = p3; signals[id].links[i][3] = p4;
                                }
                            }
                        }

                        if (fileDelitimiter == "[routes]")
                        {
                            Route tr;
                            int len, amt;
                            worldfile >> amt >> len;
                            string z(len, '0');
                            routes.push_back({z, " "});
                            for (int i = 0; i < amt; i++) {
                                worldfile >> tr.switchpattern >> tr.name >> tr.color;
                                routes.push_back(tr);
                            }

                        }
                    }
                }
                worldfile.close();

                cout << "Successfully loaded " << mapname << endl;
            }
            else if (delimiter == "[consist]") {
                session >> mapname >> trackID;

                if (trackID > tracks.size()-1) {
                    cout << "Invalid track (" << trackID << "); Consist skipped." << endl;
                    continue;
                }

                for (int i = 0; i < consist_info.size(); i++) {
                    if (consist_info[i].name == mapname) {
                        Consist c;

                        c.parameters = phys_info[consist_info[i].physParams];

                        if (consist_info[i].physParams != c.parameters.name) {
                            cout << c.parameters.name << endl;
                            cout << "Consist spawn unsuccessful." << endl;
                            break;
                        }

                        c.init(consists.size(), mixer, sounds, routes);

                        double baseX = (tracks[trackID].point1[0]+tracks[trackID].point2[0])/2.0;
                        double baseY = (tracks[trackID].point1[1]+tracks[trackID].point2[1])/2.0;
                        c.trackSequence.push_back(trackID);

                        for (int l = 0; l < size(consist_info[i].carParams); l++)
                            for (int m = 0; m < car_presets.size(); m++) {
                                if (car_presets[m].name == consist_info[i].carParams[l])
                                    c.addTrain(objects, car_presets[m]);
                            }

                        for (int l = 0; l < consist_info[i].bogeyAmt; l++) {
                            bogey b;
                            b.track = trackID;
                            b.pos[0] = baseX + ((-0.5 + consist_info[i].bogeyAmt/4.0-l/2)*consist_info[i].trainLen + (1 - (l%2)*2)*consist_info[i].bogeyDiff)*tracks[trackID].vec[0];
                            b.pos[1] = baseY + ((-0.5 + consist_info[i].bogeyAmt/4.0-l/2)*consist_info[i].trainLen + (1 - (l%2)*2)*consist_info[i].bogeyDiff)*tracks[trackID].vec[1];
                            b.mod = 1;

                            c.bogeys.push_back(b);
                        }

                        for (int l = 0; l < size(c.parameters.uiObjects); l++)
                            c.uiStates.push_back(0);

                        int par;
                        session >> par;
                        if (par == 1) {
                            session >> par;
                            if (par == -1) c.switchCab();
                            if (par ==  1) { c.switchCab(); c.switchCab(); }
                            session >> c.routeID >> c.routeID_r;
                            for (int l = 0; l < size(c.parameters.uiObjects); l++) {
                                if (c.parameters.uiObjects[l].type == 2 && (
                                    c.parameters.uiObjects[l].con == "__gv" ||
                                    c.parameters.uiObjects[l].con == "__mk" ||
                                    c.parameters.uiObjects[l].con == "_sig" ||
                                    c.parameters.uiObjects[l].con == "__ad"
                                    ))
                                    c.uiStates[l] = 1;
                            }
                        }

                        consists.push_back(c);
                        mapname = "";
                        break;
                    }
                }
            }
        }

        session.close();
    }

    SDL_Surface* skyboxScaled = SDL_CreateSurface(frameW, frameH, SDL_PIXELFORMAT_XRGB8888);
    SDL_BlitSurfaceScaled(skybox, nullptr, skyboxScaled, nullptr, SDL_SCALEMODE_PIXELART);

    SDL_Texture* framebuffer = SDL_CreateTexture(render,
                                                 SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, frameW, frameH);
    SDL_SetTextureScaleMode(framebuffer, SDL_SCALEMODE_NEAREST);

    quit = false;

    // main cycle

    double base_vecX, base_vecY, dirX, dirY, planeX, planeY, rayDirX0, rayDirX1, rayDirY0, rayDirY1;
    vector<slice> slices;
    slices.reserve(64);

    while (quit == false)
    {
        // какая-то магия с фреймбуфером

        Uint32* fb = nullptr;
        int fbPitch = 0;
        SDL_LockTexture(framebuffer, NULL, (void**)&fb, &fbPitch);
        fbPitch /= sizeof(Uint32);

        //cout << "framebuffer init good\n";
        {
            const Uint32* skyPix = (const Uint32*)skyboxScaled->pixels;
            const int skyPitch = skyboxScaled->pitch / sizeof(Uint32);
            for (int y = 0; y < frameH; y++) {
                memcpy(fb + y * fbPitch, skyPix + y * skyPitch, frameW * sizeof(Uint32));
            }
        }

        //cout << "framebuffer copy good\n";

        base_vecX = cos(angle);
        base_vecY = sin(angle);

        planeX = -base_vecY;
        planeY =  base_vecX;

        rayDirX0 = base_vecX + base_vecY;
        rayDirY0 = base_vecY - base_vecX;
        rayDirX1 = base_vecX - base_vecY;
        rayDirY1 = base_vecY + base_vecX;
        sector s;

        for (int x=0; x < dispW; x++) {

            double mod_angle = atan2(x-dispW/2, dispD);
            double mod_vecX = cos(mod_angle);
            double mod_vecY = sin(mod_angle);

            double rvecX = cos(angle+mod_angle);
            double rvecY = sin(angle+mod_angle);

            double pdist = 0;

            bool calculate = true;

            double rayX = posX, rayY = posY;
            int ray_bX = posX/tilesize, ray_bY = posY/tilesize;

            double line1[] {rvecY, -rvecX, -(rayX*rvecY-rvecX*rayY)};

            slices.clear();

            double dc, dl;


            while (pdist < drawDist) {
                if (-1 < ray_bX && ray_bX < tilemapW && -1 < ray_bY && ray_bY < tilemapH)
                {
                    if (tilemap[ray_bX+ray_bY*tilemapW].size() > 0)
                    {
                        for (int relid = 0; relid < tilemap[ray_bX+ray_bY*tilemapW].size(); relid++) {
                            int line_id = tilemap[ray_bX+ray_bY*tilemapW][relid];

                            bool flag = true;

                            Linedef& ln = lines[line_id];

                            auto [cx, cy] = intersect(line1, ln.line, ln.point1, ln.point2, ray_bX, ray_bY);

                            if (flag && !isnan(cx) && (cx-posX) * rvecX + (cy-posY) * rvecY > 0.001) {

                                dc = dist(ln.point2[0]-cx, ln.point2[1]-cy);
                                dl = dist(ln.point1[0]-ln.point2[0], ln.point1[1]-ln.point2[1]);
                                int vertid;

                                if (ln.tile) vertid =int(ln.tmap.w+dc+ln.texOffset)%ln.tmap.w;
                                else vertid = min(int(dc/dl*ln.tmap.w), ln.tmap.w-1);

                                if (signals[ln.signalled].trip) vertid += ln.tmap.w;

                                double temp_dist = abs(mod_vecX*dist(posX-cx, posY-cy));
                                bool draw = (rvecX*ln.line[0] + rvecY*ln.line[1] < 0) || ln.twosided;

                                slices.push_back(slice {temp_dist, 0, ln.zpos, ln.height, draw, ln.transparent, ln.twosided, {
                                    ln.tmap.x+vertid, ln.tmap.y, 1, ln.tmap.h}, -1});
                            }

                        }
                    }
                }

                for (int obj_id = 0; obj_id < size(objects); obj_id++)
                {
                    if (abs(objects[obj_id].blockX - ray_bX) <= objects[obj_id].blocksize &&
                        abs(objects[obj_id].blockY - ray_bY) <= objects[obj_id].blocksize) {

                        for (int line_id = 0; line_id < size(objects[obj_id].point_definitions); line_id++) {
                            Linedef& ln = objects[obj_id].lines[line_id];

                            auto [cx, cy] = intersect(line1, ln.line, ln.point1, ln.point2, ray_bX, ray_bY);

                            if (!isnan(cx) && (cx-posX) * rvecX + (cy-posY) * rvecY > 0.001) {

                                dc = dist(ln.point2[0]-cx, ln.point2[1]-cy);
                                dl = dist(ln.point1[0]-ln.point2[0], ln.point1[1]-ln.point2[1]);
                                int vertid;

                                if (ln.tile) vertid =int(ln.tmap.w+dc)%ln.tmap.w;
                                else vertid = min(int(dc/dl*ln.tmap.w), ln.tmap.w-1);

                                double temp_dist = abs(mod_vecX*dist(posX-cx, posY-cy));
                                bool draw = (rvecX*ln.line[0] + rvecY*ln.line[1] < 0);

                                slices.push_back(slice {temp_dist, objects[obj_id].textureID,
                                    ln.zpos, ln.height, draw, true, false, {
                                    ln.tmap.x+vertid, ln.tmap.y+ln.tmap.h*ln.drawOffset, 1, ln.tmap.h}, objects[obj_id].link});
                            }
                        }
                    }

                }

                int collideX = ray_bX*tilesize;
                if (rvecX > 0) collideX += tilesize;

                int collideY = ray_bY*tilesize;
                if (rvecY > 0) collideY += tilesize;

                if (rvecX == 0) {
                    pdist += abs(collideY-rayY);
                    rayY = collideY;
                    ray_bY += sgn(rvecY);

                }
                else if (rvecY == 0) {
                    pdist += abs(collideX-rayX);
                    rayX = collideX;
                    ray_bX += sgn(rvecX);

                }
                else {

                    double distX = abs((rayX - collideX)/rvecX);
                    double distY = abs((rayY - collideY)/rvecY);

                    if (distX < distY) {
                        pdist += distX;
                        rayX  = collideX;
                        rayY += distX*rvecY;
                        ray_bX += sgn(rvecX);

                    }
                    else {
                        pdist += distY;
                        rayX += distY*rvecX;
                        rayY  = collideY;
                        ray_bY += sgn(rvecY);

                    }
                }
            }

            //cout << "line " << x <<" raycast good\n";

            int floor_line = frameH/2+1, floor_target = frameH/2, floor_final = frameH/2;
            int floor_height = 0;
            int ceil_line = frameH/2-1, ceil_target = frameH/2, ceil_final = frameH/2;
            int ceil_height = 64;
            bool ceilundef = true, floorundef = true;

            double diffX = (rayDirX1 - rayDirX0) * x / dispW + rayDirX0;
            double diffY = (rayDirY1 - rayDirY0) * x / dispW + rayDirY0;
            double rowDistance, floorX, floorY;
            int bfX, bfY, r, g, b;

            int j = 480;
            while (j > 0 && (ceilundef || floorundef)) {

                bfX = (posX + j * diffX) / tilesize;
                bfY = (posY + j * diffY) / tilesize;

                if (floorundef) {
                        if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH) {
                                s = sectors[bfX+bfY*tilemapW];
                                if (s.fx || s.fy) {
                                    floor_height = s.fh;
                                    floorundef = false;
                                }
                        }
                }
                if (ceilundef) {
                        if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH) {
                                s = sectors[bfX+bfY*tilemapW];
                                if (s.cx || s.cy) {
                                    ceil_height = s.ch;
                                    ceilundef = false;
                                }
                        }
                }

                j -= 960;
            }

            stable_sort(slices.begin(), slices.end(), slice_comp);

            for (int i = 0; i < size(slices); i++)
            {
                double top_scale = (slices[i].zpos+slices[i].height-posZ)/32.0;
                int top_height = frameH/2 - (furthestDist / 2 / slices[i].dist)*top_scale;
                double low_scale = (slices[i].zpos - posZ)/32.0;
                int low_height = frameH/2 - (furthestDist / 2 / slices[i].dist)*low_scale;
                int height = low_height - top_height;

                if (slices[i].twosided) {
                    floor_target = low_height;
                    ceil_target = top_height;
                }
                else {
                    floor_target = top_height;
                    ceil_target = low_height;
                }


                if (slices[i].draw)
                {
                    if (top_height < frameH/2) floor_target = frameH/2-(furthestDist/2/slices[i].dist)*(floor_height-posZ)/32.0;
                    else if (!slices[i].transparent) floor_height = slices[i].zpos+slices[i].height;

                    if (low_height > frameH/2) ceil_target =  frameH/2-(furthestDist/2/slices[i].dist)*(ceil_height -posZ)/32.0;
                    else if (!slices[i].transparent) ceil_height = slices[i].zpos;

                }
                else
                {
                    if (top_height < frameH/2) floor_target = frameH-top_height;
                    else if (!slices[i].transparent) floor_height = slices[i].zpos;

                    if (low_height > frameH/2) ceil_target = frameH-low_height;
                    else if (!slices[i].transparent) ceil_height = slices[i].zpos+slices[i].height;
                }
                if (frameH/2+1 != floor_line) floor_line -= 1;
                if (frameH/2-1 != ceil_line) ceil_line += 1;

                while (frameH/2 < floor_line && floor_line <= floor_target && floor_line < frameH)
                {
                    //cout << floor_height << endl;
                    int p = abs(frameH/2 - floor_line);
                    rowDistance = (posZ-floor_height)/32.0 * (furthestDist / 2.0) / p;
                    floorX = (posX + rowDistance * diffX);
                    floorY = (posY + rowDistance * diffY);
                    bfX = floorX / tilesize;
                    bfY = floorY / tilesize;

                    if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH)
                    {
                        s = sectors[bfX+bfY*tilemapW];
                        if (s.fx || s.fy) {
                            int texX = int(floorX)%32;
                            int texY = int(floorY)%32;

                            Uint32 color = getPixel(flats,
                                32*s.fx + texX,
                                32*s.fy + texY);
                            if ((color & 0x00FFFFFFu) != FLATS_COLORKEY) {
                                int fby = floor_line;
                                if (fby >= 0 && fby < frameH)
                                    fb[fby * fbPitch + x] = fadepixel(color, rowDistance);
                            }
                        }
                    }

                    floor_line++;
                }

                while (frameH/2+1 > ceil_line && ceil_line >= ceil_target && ceil_line > -2) {
                    int p = abs(frameH/2-ceil_line);
                    rowDistance = (ceil_height - posZ)/32.0 * (furthestDist / 2.0) / p;
                    floorX = (posX + rowDistance * diffX);
                    floorY = (posY + rowDistance * diffY);
                    bfX = floorX / tilesize;
                    bfY = floorY / tilesize;

                    if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH) {
                        s = sectors[bfX+bfY*tilemapW];
                        if (s.cx || s.cy) {
                            int texX = int(floorX)%32;
                            int texY = int(floorY)%32;

                            Uint32 color = getPixel(flats,
                                32*s.cx + texX,
                                32*s.cy + texY);
                            if ((color & 0x00FFFFFFu) != FLATS_COLORKEY) {
                                int fby = ceil_line;
                                if (fby >= 0 && fby < frameH)
                                    fb[fby * fbPitch + x] = fadepixel(color, rowDistance);
                            }
                        }
                    }

                    ceil_line--;
                }



                if (slices[i].draw) {
                    top_height-=2;
                    low_height+=2;
                    height = low_height - top_height;

                    double step = (double)height / slices[i].source.h;
                    double targ = top_height;

                    for (int j = 0; j < slices[i].source.h; j++) {
                        if (targ + step >= 0 && targ <= frameH) {
                            Uint32 color = getPixel(surfaces[slices[i].texID],
                                                    slices[i].source.x,
                                                    slices[i].source.y + j);
                            int screenTop = (int)max(targ, 0.0);
                            int screenBot = (int)min(targ + step, (double)frameH);
                            if (screenBot <= screenTop) screenBot = screenTop + 1;

                            int fby0 = screenTop;
                            int fby1 = (screenBot + 1);
                            if (fby1 <= fby0) fby1 = fby0 + 1;

                            if ((color & 0x00FFFFFFu) != FLATS_COLORKEY) {
                                if (slices[i].link > -1 && (color & 0x00FFFFFFu) == SFT_L_COLORKEY) {
                                    color = routes[consists[slices[i].link].routeID  ].color;
                                }
                                if (slices[i].link > -1 && (color & 0x00FFFFFFu) == SFT_R_COLORKEY) {
                                    color = routes[consists[slices[i].link].routeID_r].color;
                                }

                                color = fadepixel(color, slices[i].dist);
                                for (int fby = fby0; fby < fby1; fby++) {
                                    if (fby >= 0 && fby < frameH)
                                        fb[fby * fbPitch + x] = color;
                                }
                            }
                        }
                        targ += step;
                    }


                    if (low_height > frameH/2) {
                        if (!slices[i].transparent || slices[i].twosided) floor_height = slices[i].zpos;
                        floor_line = low_height;
                    }

                    if (top_height < frameH/2) {
                        if (!slices[i].transparent || slices[i].twosided) ceil_height = slices[i].zpos + slices[i].height;
                        if (slices[i].zpos + slices[i].height == ceil_height) ceil_line = top_height;
                    }

                    if (slices[i].transparent) {
                        floor_line-=2;
                        ceil_line +=2;
                    }

                    //ceil_line++;

                }
                else {
                    if (top_height > frameH/2 && !slices[i].transparent) {
                        floor_height = slices[i].zpos + slices[i].height;
                        floor_line = top_height;
                    }

                    if (low_height < frameH/2 && !slices[i].transparent) {
                        ceil_height = slices[i].zpos;
                        ceil_line = low_height;
                    }
                }
            }


            while (frameH/2 < floor_line && floor_line < frameH)
            {
                //cout << floor_height << endl;
                int p = abs(frameH/2 - floor_line);
                rowDistance = (posZ-floor_height)/32.0 * (furthestDist / 2.0) / p;
                floorX = (posX + rowDistance * diffX);
                floorY = (posY + rowDistance * diffY);
                bfX = floorX / tilesize;
                bfY = floorY / tilesize;

                if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH)
                {
                    s = sectors[bfX+bfY*tilemapW];
                    if (s.fx || s.fy) {
                        int texX = int(floorX)%32;
                        int texY = int(floorY)%32;

                        Uint32 color = getPixel(flats,
                            32*s.fx + texX,
                            32*s.fy + texY);
                        if ((color & 0x00FFFFFFu) != FLATS_COLORKEY) {
                            color = fadepixel(color, rowDistance);
                            int fby = floor_line;
                            if (fby >= 0 && fby < frameH)
                                fb[fby * fbPitch + x] = color;
                        }
                    }
                }

                floor_line++;
            }

            while (frameH/2+1 > ceil_line && ceil_line > -1 ) {
                int p = abs(frameH/2-ceil_line);
                rowDistance = (ceil_height - posZ)/32.0 * (furthestDist / 2.0) / p;
                floorX = (posX + rowDistance * diffX);
                floorY = (posY + rowDistance * diffY);
                bfX = floorX / tilesize;
                bfY = floorY / tilesize;

                if (-1 < bfX && bfX < tilemapW && -1 < bfY && bfY < tilemapH) {
                    s = sectors[bfX+bfY*tilemapW];
                    if (s.cx || s.cy) {
                        int texX = int(floorX)%32;
                        int texY = int(floorY)%32;

                        Uint32 color = getPixel(flats,
                            32*s.cx + texX,
                            32*s.cy + texY);
                        if ((color & 0x00FFFFFFu) != FLATS_COLORKEY) {
                            color = fadepixel(color, rowDistance);
                            int fby = ceil_line;
                            if (fby >= 0 && fby < frameH)
                                fb[fby * fbPitch + x] = color;
                        }
                    }
                }

                ceil_line--;
            }
            //cout << "line " << x <<" draw good\n";
        }


        SDL_UnlockTexture(framebuffer);

        SDL_SetRenderDrawColor(render, 0, 0, 0, 255);
        SDL_RenderClear(render);
        SDL_RenderTexture(render, framebuffer, NULL, NULL); // блит

        current_time = SDL_GetTicks();
        dT = (current_time - last_time) / 1000.0f;
        int fps = 0;
        if (dT > 0) fps = (int)(60 * (double)(16.67 / (current_time - last_time)));
        last_time = current_time;

        if (driving != -1) { lockMouse = false;}

        if (lockMouse) SDL_SetWindowRelativeMouseMode(window, true);
        else SDL_SetWindowRelativeMouseMode(window, false);

        const bool *keys = SDL_GetKeyboardState(NULL);
        mouseClick = false;
        while(SDL_PollEvent(&e) == true)
        {
            //If event is quit type
            if(e.type == SDL_EVENT_QUIT) {
                quit = true;
            }

            if(e.type == SDL_EVENT_MOUSE_MOTION && lockMouse) {
                angle += e.motion.xrel*2.0/sW;
            }

            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) mouseClick = true;

            if (e.type == SDL_EVENT_KEY_DOWN) {
                if (e.key.key == SDLK_ESCAPE && driving == -1) {
                    lockMouse = !lockMouse;
                }
                if (e.key.key == SDLK_TAB && !empty(consists)) {
                    driving += 1;
                    if (driving == size(consists)) {driving = -1; lockMouse = true;};
                }

                if (e.key.key == SDLK_E && !empty(consists)) {
                    if (driving == -1) {
                        Object* o;
                        int minDist = 100000, tarID = -1, bX = posX/tilesize, bY = posY/tilesize;
                        for (int conID = 0; conID < size(consists); conID++) {
                            if (consists[conID].pDist < minDist) {
                                minDist = consists[conID].pDist; tarID = conID;
                            }
                        }
                        if (tarID > -1 && minDist < 160) {
                            driving = tarID;
                        }
                    }
                    else {driving = -1; lockMouse = true;}
                }
                if (e.key.key == SDLK_Z && driving != -1) consists[driving].switchCab();
                if (e.key.key == SDLK_X && driving != -1) consists[driving].signalling = !consists[driving].signalling;
                if (e.key.key == SDLK_C && driving != -1) consists[driving].autodrive = !consists[driving].autodrive;


                if (e.key.key == SDLK_W && driving != -1 && consists[driving].kmState < consists[driving].parameters.kmLimits[1]) consists[driving].kmState ++;
                if (e.key.key == SDLK_S && driving != -1 && consists[driving].kmState + consists[driving].parameters.kmLimits[0] > 0) consists[driving].kmState--;

                if (e.key.key == SDLK_A && driving != -1 && consists[driving].tkState < consists[driving].parameters.tkLimits[1]) consists[driving].tkState ++;
                if (e.key.key == SDLK_D && driving != -1 && consists[driving].tkState + consists[driving].parameters.tkLimits[0] > 0) consists[driving].tkState--;
            }
        }

        // темп управлнеие


        if (driving > -1) {
            SDL_MouseButtonFlags mFlags = SDL_GetMouseState(&mouseX, &mouseY);
            mouseHeld = mFlags & SDL_BUTTON_MASK(SDL_BUTTON_LEFT);

            SDL_Texture* priborTex = priborTextures[consists[driving].parameters.textureID];
            Object* tempObj = &objects[consists[driving].objectLinks[0]];

            if (consists[driving].tractionVec < 0)
                tempObj = &objects[consists[driving].objectLinks[consists[driving].objectLinks.size()-1]];
            posX = (tempObj -> posX-sin(tempObj -> angle)*32);
            posY = (tempObj -> posY+cos(tempObj -> angle)*32);
            angle = tempObj -> angle+3.14/2;

            if (keys[SDL_SCANCODE_Q]) consists[driving].requester = true;

            if (consists[driving].switchF == 0 || !consists[driving].autodrive) {
                if (keys[SDL_SCANCODE_LALT]) consists[driving].diverge = true;
                else consists[driving].diverge = false;
            }



            srcRect = { 0.0f, 0.0f, 512.0f, 384.0f };
            dstRect = { (float)(0), (float)(0), (float)sW, (float)sH };
            SDL_RenderTexture(render, priborTex, &srcRect, &dstRect);

            uiObject* uiPtr = nullptr;
            int*    link = nullptr;
            string  con  = "";

            for (int i = 0; i < size(consists[driving].uiStates); i++) {
                link = &consists[driving].uiStates[i];
                uiPtr = &consists[driving].parameters.uiObjects[i];
                con = consists[driving].parameters.uiObjects[i].con;
                switch (consists[driving].parameters.uiObjects[i].type) {
                case 0: break;
                case 1:
                    if (false) return 67;
                    // most _abc-formatted inherit classic ru names (i. e. VRK - Вращение РК, RK Spin)
                    // as speed lamps don't have a classic name, they use spXX abbreviation.
                    else if (con == "_vrk") *link = consists[driving].rkState < consists[driving].rkTarget;
                    else if (con == "_srp") *link = consists[driving].overload;
                    else if (con == "_vav") *link = consists[driving].autodrive;
                    else if (con == "_lsd") *link = consists[driving].doorL > 0 || consists[driving].doorR > 0;

                    else if (con == "sp00") *link = consists[driving].autodriveMaxSpeed == 0;
                    else if (con == "sp40") *link = consists[driving].autodriveMaxSpeed == 100;
                    else if (con == "sp60") *link = consists[driving].autodriveMaxSpeed == 150;
                    else if (con == "sp70") *link = consists[driving].autodriveMaxSpeed == 175;
                    else if (con == "sp80") *link = consists[driving].autodriveMaxSpeed >= 200;

                    else if (con == "sigq") *link = consists[driving].requester;
                    else if (con == "sigd") *link = signals[consists[driving].listenSignalF].trip;
                    break;
                case 2:
                    if (0 <= mouseX - uiPtr->pos[0]*scale && mouseX - uiPtr->pos[0]*scale <= uiPtr->texSize[0]*scale &&
                        0 <= mouseY - uiPtr->pos[1]*scale && mouseY - uiPtr->pos[1]*scale <= uiPtr->texSize[1]*scale &&
                        mouseClick) {
                        *link = !*link;
                        if (uiPtr->soundPtr[*link] != -1 && uiPtr->soundPtr[*link] < sounds.size()) {
                            MIX_SetTrackAudio(consists[driving].clickCh, sounds[uiPtr->soundPtr[*link]]);
                            MIX_PlayTrack(consists[driving].clickCh, 0);
                        }
                    }
                    break;
                case 3:
                    if (0 <= mouseX - uiPtr->pos[0]*scale && mouseX - uiPtr->pos[0]*scale <= uiPtr->texSize[0]*scale &&
                        0 <= mouseY - uiPtr->pos[1]*scale && mouseY - uiPtr->pos[1]*scale <= uiPtr->texSize[1]*scale &&
                        (mouseClick || mouseHeld && *link)) {
                        if (!*link) {
                            MIX_SetTrackAudio(consists[driving].clickCh, sounds[uiPtr->soundPtr[!*link]]);
                            MIX_PlayTrack(consists[driving].clickCh, 0);
                        }
                        *link = true;
                    }
                    else {
                        if (*link) {
                            MIX_SetTrackAudio(consists[driving].clickCh, sounds[uiPtr->soundPtr[!*link]]);
                            MIX_PlayTrack(consists[driving].clickCh, 0);
                        }
                        *link = false;
                    }
                    break;
                case 4:
                    if (false) return 67;
                    else if (con == "vel0") *link = consists[driving].velocity*0.4/100;
                    else if (con == "vel1") *link = int(consists[driving].velocity*0.4/10)%10;
                    else if (con == "vel2") *link = int(consists[driving].velocity*0.4   )%10;
                    else if (con == "vel3") *link = int(consists[driving].velocity*0.4*10)%10;
                    else if (con == "prs0") *link = consists[driving].pressure/100;
                    else if (con == "prs1") *link = int(consists[driving].pressure/10)%10;
                    else if (con == "prs2") *link = int(consists[driving].pressure   )%10;
                    else if (con == "prs3") *link = int(consists[driving].pressure*10)%10;

                    break;

                }

                if (consists[driving].parameters.uiObjects[i].type > 0) {
                    srcRect = {
                        float(uiPtr->texPos[0]+uiPtr->texSize[0]*consists[driving].uiStates[i]),
                        float(uiPtr->texPos[1]),
                        float(uiPtr->texSize[0]), float(uiPtr->texSize[1])
                    };
                    dstRect = {
                        float(uiPtr->pos[0]*scale),     float(uiPtr->pos[1]*scale),
                        float(uiPtr->texSize[0]*scale), float(uiPtr->texSize[1]*scale)
                    };
                    SDL_RenderTexture(render, priborTex, &srcRect, &dstRect);

                }
            }

            km = consists[driving].parameters.kmLimits[0] + consists[driving].kmState;
            uiPtr = &consists[driving].parameters.kmGraphics[km];
            srcRect = {
                float(uiPtr->texPos[0]),  float(uiPtr->texPos[1]),
                float(uiPtr->texSize[0]), float(uiPtr->texSize[1])
            };
            dstRect = {
                float(uiPtr->pos[0]*scale),     float(uiPtr->pos[1]*scale),
                float(uiPtr->texSize[0]*scale), float(uiPtr->texSize[1]*scale)
            };
            SDL_RenderTexture(render, priborTex, &srcRect, &dstRect);

            // да, km это контроллер машиниста. но так дешевле
            km = consists[driving].parameters.tkLimits[0] + consists[driving].tkState;
            uiPtr = &consists[driving].parameters.tkGraphics[km];
            srcRect = {
                float(uiPtr->texPos[0]),  float(uiPtr->texPos[1]),
                float(uiPtr->texSize[0]), float(uiPtr->texSize[1])
            };
            dstRect = {
                float(uiPtr->pos[0]*scale),     float(uiPtr->pos[1]*scale),
                float(uiPtr->texSize[0]*scale), float(uiPtr->texSize[1]*scale)
            };
            SDL_RenderTexture(render, priborTex, &srcRect, &dstRect);

            int scale = 2;

            if (routeSel) {

                srcRect = {196, 182, 16, 54};
                dstRect = {0, 20, 16*scale, 54*scale};
                SDL_RenderTexture(render, uiTex, &srcRect, &dstRect);
                srcRect = {213, 182, 18, 54};
                dstRect = {16*scale, 20, 18*scale*24, 54*scale};
                SDL_RenderTexture(render, uiTex, &srcRect, &dstRect);
                srcRect = {232, 182, 18, 54};
                dstRect = {scale*(16+18*24), 20, 18*scale, 54*scale};
                SDL_RenderTexture(render, uiTex, &srcRect, &dstRect);

                defFont.blit(render, {38, 32}, routes[consists[driving].routeID  ].name, scale);
                defFont.blit(render, {38, 78}, routes[consists[driving].routeID_r].name, scale);

                if (mouseClick && 20 < mouseY && mouseY < 20+27*scale) {
                    if (mouseX < 16*scale) consists[driving].routeID--;
                    if (mouseX > scale*(16+18*24) && mouseX < scale*(16+18*25)) consists[driving].routeID++;
                }

                if (consists[driving].routeID <  0) consists[driving].routeID = routes.size()-1;
                if (consists[driving].routeID >=routes.size()) consists[driving].routeID = 0;
                if (mouseClick && 20+27*scale < mouseY && mouseY < 20+27*scale*2) {
                    if (mouseX < 16*scale) consists[driving].routeID_r--;
                    if (mouseX > scale*(16+18*24) && mouseX < scale*(16+18*25)) consists[driving].routeID_r++;
                }

                if (consists[driving].routeID_r <  0) consists[driving].routeID_r = routes.size()-1;
                if (consists[driving].routeID_r >=routes.size()) consists[driving].routeID_r = 0;
            }

            srcRect = {157+19*routeSel, 182, 19, 54};
            dstRect = {scale*(16+18*25)*routeSel, 20, 19*scale, 54*scale};
            SDL_RenderTexture(render, uiTex, &srcRect, &dstRect);

            if (mouseClick && 20 < mouseY && mouseY < 20+54*scale && 0 < mouseX - dstRect.x && mouseX - dstRect.x < 19*scale)
                routeSel = !routeSel;

        }


        if (keys[SDL_SCANCODE_LEFT] && driving == -1 && !lockMouse) angle -= 2*dT;
        if (keys[SDL_SCANCODE_RIGHT] && driving == -1 && !lockMouse) angle += 2*dT;
        if ((keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_DOWN]) && driving < 0) {
            double newX = posX-cos(angle)*speed*dT, newY = posY-sin(angle)*speed*dT;
            if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])
                {newX = posX+cos(angle)*speed*dT, newY = posY+sin(angle)*speed*dT;}
            double hitboxA[] = {newX-2, newY-2};
            double hitboxB[] = {newX+2, newY-2};
            double hitboxC[] = {newX+2, newY+2};
            double hitboxD[] = {newX-2, newY+2};
            int bx = newX/tilesize, by = newY/tilesize, mH = 0;
            Linedef ln;
            for (int dx = -1; dx < 2; dx++) {
                for (int dy = -1; dy < 2; dy++) {
                    if (0 <= bx+dx && bx+dx < tilemapW && 0 <= by+dy && by+dy <= tilemapH) {
                        for (int i = 0; i < size(tilemap[bx+dx+(by+dy)*tilemapW]); i++) {
                            ln = lines[tilemap[bx+dx+(by+dy)*tilemapW][i]];
                            if (ln.zpos < posZ+32) {
                                if (collide(0, 1, -newY-2, ln.line, ln.point1, ln.point2, hitboxC, hitboxD))
                                     mH = max(mH, ln.zpos+ln.height);
                                else if (collide(0, 1, -newY+2, ln.line, ln.point1, ln.point2, hitboxA, hitboxB))
                                     mH = max(mH, ln.zpos+ln.height);
                                else if (collide(1, 0, -newX-2, ln.line, ln.point1, ln.point2, hitboxC, hitboxB))
                                     mH = max(mH, ln.zpos+ln.height);
                                else if (collide(1, 0, -newX+2, ln.line, ln.point1, ln.point2, hitboxA, hitboxD))
                                     mH = max(mH, ln.zpos+ln.height);
                            }
                        }
                    }
                }
            }
            if (mH <= 10) {
                posX = newX;
                posY = newY;
            }
        }

        int mH = -128, bx, by;
        for (int dx = -2; dx < 3; dx+=4) {
            for (int dy = -2; dy < 3; dy+=4) {
                bx = (posX+dx)/tilesize; by = (posY+dy)/tilesize;
                if (0 <= bx && bx < tilemapW && 0 <= by && by < tilemapH) {
                    if (sectors[bx+by*tilemapW].fx || sectors[bx+by*tilemapW].fy) mH = max(mH, sectors[bx+by*tilemapW].fh);
                }
            }
        }
        posZ = mH + 32;

        // track sequencer
        //string zzz = "";
        //for (int& i : consists[0].trackSequence) {
        //    zzz += to_string(i)+" ";
        //}
        //fpsFont.blit(render, {20, 40}, zzz, 3);

        if (angle <   0) angle += 2*3.14;
        if (angle > 2*3.14) angle -= 2*3.14;

        for (int i=0; i<size(blockOccupation); i++) blockOccupation[i] = false;
        for (int i=0; i<size(requesters); i++) requesters[i] = 0;


        if (!empty(consists))
        {
            for (int i=0; i<size(consists); i++)
            {
                for (int j=0; j<cpf; ++j) {
                    consists[i].physTick(dT, signals, sounds);
                    consists[i].update(dT, objects, tracks, signals, signalMap, sounds, routes);
                }
                blockOccupation[consists[i].occupiedSignal] = true;
                requesters[consists[i].requestF] += (1+consists[i].diverge)*consists[i].requester;
            }
        }


        if (!empty(signals))
        {
            for (int i=0; i<size(signals); i++)
            {
                signals[i].update(signals, requesters, blockOccupation);
            }
        }


        for (int i=0; i<objects.size(); i++)
            if (!objects[i].purged) {
                objects[i].update();
                objects[i].pDist = dist((posX-objects[i].posX),(posY-objects[i].posY));

            }

        if (showfps) {

            fpsFont.blit(render, {sW - 4 - fpsFont.len(to_string(fps), 4), 16}, to_string(fps), 4);
        }


        SDL_RenderPresent(render);


    }

    for (int i = 0; i < surfaces.size(); i++) SDL_DestroySurface(surfaces[i]);
    for (int i = 0; i < priborTextures.size(); i++) SDL_DestroyTexture(priborTextures[i]);
    for (int i = 0; i < sounds.size(); i++) MIX_DestroyAudio(sounds[i]);
    for (int i = 0; i < consists.size(); i++) consists[i].purge();

    MIX_DestroyMixer(mixer);

    SDL_DestroyTexture(framebuffer);
    SDL_DestroyTexture(spritesTex);
    SDL_DestroyTexture(uiTex);
    SDL_DestroySurface(skyboxScaled);
    SDL_DestroySurface(flats);
    SDL_DestroySurface(skybox);
    SDL_DestroyRenderer(render);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}

// ╔═════════════╗  ╔═════════════╗
// ╟──────┬──────╢  ╟──────┬──────╢
// ║      │      ╠══╣      │      ║
// ╚═════════════╝  ╚═════════════╝

// КОГДА Я БЛЯТЬ УСПЕЛ НАДРИСТАТЬ >2К СТРОК

