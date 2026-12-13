/* Types shared by the supervisor, the brake driver and the simulator. */
#ifndef ATP_TYPES_H
#define ATP_TYPES_H

typedef enum {
    BRAKE_NONE = 0,
    BRAKE_SERVICE = 1,
    BRAKE_EMERGENCY = 2
} brake_level_t;

typedef enum {
    MODE_SUPERVISED = 0, /* continuous ETCS-style supervision */
    MODE_LEGACY = 1      /* ASFA-style: speed checked only at balises */
} atp_mode_t;

#endif
