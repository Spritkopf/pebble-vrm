Pebble.addEventListener("ready", function (e) {
  console.log("pkjs ready - baseline round-trip test");

  // Watch -> JS verification: log whatever the C app sent on startup.
  // (Handled in the appmessage listener below.)

  // JS -> Watch verification: send a test value for AC_IMPORT.
  Pebble.sendAppMessage(
    { "AC_IMPORT": "JS->C OK" },
    function () {
      console.log("AppMessage sent, ACK received");
    },
    function (err) {
      console.log("AppMessage NACK: " + JSON.stringify(err));
    }
  );
});

Pebble.addEventListener("appmessage", function (e) {
  console.log("AppMessage from watch: " + JSON.stringify(e.payload));
});