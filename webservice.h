//***************************************************************************
// Web Service
// File webservice.h
// This code is distributed under the terms and conditions of the
// GNU GENERAL PUBLIC LICENSE. See the file LICENSE for details.
// Date 28.12.2021 - Jörg Wendel
//***************************************************************************

#pragma once

//***************************************************************************
// Class Web Service
//***************************************************************************

class cWebService
{
   public:

      enum Event
      {
         evUnknown,
         evLogin,
         evLogout,
         evPageChange,
         evData,
         evInit,
         evToggleIo,
         evToggleMode,
         evStoreConfig,
         evGetToken,
         evSetup,
         evStoreIoSetup,
         evChartData,
         evLogMessage,

         evUserDetails,
         evStoreUserConfig,
         evChangePasswd,

         evCommand,            // for 'Setup -> Commands' page
         evGroups,
         evGroupConfig,
         evChartbookmarks,
         evStoreChartbookmarks,
         evSyslog,
         evSystem,             // misc system commands
         evForceRefresh,
         evStoreDashboards,
         evAlerts,
         evStoreAlerts,
         evImageConfig,
         evSchema,
         evStoreSchema,
         evStoreSensorSetup,
         evLmcAction,
         evGpioData,
         evCheckLuaScript,
         evGpsLive,
         evGpsTour,
         evActivities,
         evHaspPages,
         evStoreHaspPages,
         evHomeMatic,
         evStoreHtmlWidgets,
         evMqttConverters,
         evZigbee,
         evDnsmasq,
         evP4Menu,
         evP4Cmd,
         evP4Raw,
         evP4Errors,
         evP4Pellets,
         evP4PelletsAdd,
         evVdrWakeup,
         evShortcuts,          // the list of the user for the smartphone (webapi.c)

         evCount
      };

      enum ClientType
      {
         ctWithLogin = 0,
         ctActive
      };

      enum UserRights
      {
         urNone        = 0x00,
         urView        = 0x01,
         urControl     = 0x02,
         urFullControl = 0x04,
         urSettings    = 0x08,
         urAdmin       = 0x10
      };

      static const char* toName(Event event);
      static Event toEvent(const char* name);

      static const char* events[];
};
