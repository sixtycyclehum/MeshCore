#pragma once
//
// Mesh commands: "shoplights.on", "door", "list" ...
//
//   mesh loop:    submit() checks the request and queues a job, poll() hands back finished ones
//   network tasks: takePublish() / published() send it by MQTT or to Home Assistant
//   MQTT state:   onState() confirms it
//
// Nothing here blocks. A command is never kept for later: if the link is down it fails at once.
//

#include "Entities.h"

enum CmdResult { CMD_NOT_MINE, CMD_SILENT, CMD_REPLY, CMD_PENDING };

// How to get a late answer back to whoever asked. Filled in by the mesh side, opaque to this module.
struct ReplyTo {
  uint8_t  scope[16];     // region key captured when the request arrived
  int8_t   bot;
  uint32_t cli_id;        // web console slot
  char     prefix[4];     // "xx|" some apps put in front of CLI commands
};

class Commands {
public:
  // text = what was sent; reply is filled for CMD_REPLY
  CmdResult submit(const Requester& r, const ReplyTo& to, const char* text, char* reply, size_t sz);
  bool poll(Requester& r, ReplyTo& to, char* reply, size_t sz);    // true = one finished job

  bool takePublish(uint8_t source, int& job, char* topic, size_t tsz, char* payload, size_t psz);
  void published(int job, bool ok);
  uint32_t ticket(int job);                                        // tells a job from the next one in its slot
  void refused(int job, uint32_t ticket, const char* why);
  void accepted(int job, uint32_t ticket);                         // Home Assistant ran it
  void onState(int ent, const Entity& e, const EntityState& s);    // lock held by the caller
  void cancelEntity(int ent);
  void help(const Requester& r, int page, char* out, size_t sz);   // "Send: shoplights.on/off, door ..."

private:
  enum JobState : uint8_t { JOB_FREE = 0, JOB_QUEUED, JOB_PUBLISHING, JOB_SENT, JOB_DONE, JOB_STEPS };
  struct Job {
    uint8_t   state;
    uint8_t   ent;
    uint8_t   timeout_s;
    uint8_t   source;
    bool      has_state;      // a state topic will tell us
    bool      any_update;     // state "*"
    bool      already;        // it was in that state before we asked
    bool      is_number;
    float     number;
    EntityValue value;
    uint32_t  since;
    uint32_t  updates;
    uint32_t  log_id;
    Requester who;
    ReplyTo   to;
    char      keyword[16];
    char      payload[72];
    char      reply[80];
    uint8_t   result;
    uint32_t  ticket;
    // combined entities: the parent job runs its steps one by one, each as a child job
    uint8_t   parent1;        // child: the parent's slot + 1
    uint32_t  parent_ticket;
    bool      combo, no_wait, whole;   // whole = the reply is the entire message, no name in front
    uint8_t   step;
    ComboStep steps[COMBO_STEPS];
  };
  static const int JOBS = 8;
  Job _jobs[JOBS];
  uint32_t _next_ticket = 1;

  struct Pending { bool used; uint32_t key; uint8_t ent; char value[12]; uint8_t code; uint32_t at; };
  Pending _pend[4];

  void finish(Job& j, LogResult res, const char* fmt_reply);
  Job* parentOf(const Job& j);
  Job* freeJob();
  bool startCombo(const Requester& r, const ReplyTo& to, int idx, const Entity& e, const EntityValue& v, const char* what, char* reply, size_t sz);
  void runCombo(Job& j);
  void comboOk(Job& j, LogResult res);
  CmdResult set(const Requester& r, const ReplyTo& to, int idx, const char* value, const char* pin, bool confirmed, char* reply, size_t sz);
};

extern Commands commands;
