var xmlHttp=createXmlHttpObject();
var t=0;
var set_real_time;

function createXmlHttpObject(){
 if(window.XMLHttpRequest){
  xmlHttp=new XMLHttpRequest();
 }else{
  xmlHttp=new ActiveXObject('Microsoft.XMLHTTP');
 }
 return xmlHttp;
}
function handleServerResponse(){
	clearTimeout(set_real_time);
	var res = jsonResponse.time.split(":");
	real_time(hours=res[0],min=res[1],sec=res[2]);
	document.body.style.backgroundColor="rgb("+jsonResponse.rgb+")";
}
function real_time(hours,min,sec) {
	sec=Number(sec)+1;
	if (sec>=60){min=Number(min)+1;sec=0;}
	if (min>=60){hours=Number(hours)+1;min=0;}
	if (hours>=24){hours=0;}
	h=hours.toString();
	m=min<10?"0"+min.toString():min.toString();
	s=sec<10?"0"+sec.toString():sec.toString()
	a=h+":"+m+":"+s;
	document.getElementById("time").innerHTML = a;
	set_real_time = setTimeout("real_time("+hours+","+min+","+sec+");", 1000);
}
function restart(submit,texts){
	if (confirm(texts)) {
		server = "/restart?device=ok";
		send_request(submit,server);
		return true;
	} else {
		return false;
	}
}
function load(){
 if(xmlHttp.readyState===0 || xmlHttp.readyState===4){
  xmlHttp.open('GET','/configs.json',true);
  xmlHttp.send(null);
  xmlHttp.onload = function (e) {
      jsonResponse = JSON.parse(xmlHttp.responseText);
      loadBlock();
  }
 }
 run(0);
}
function loadBlock(data2) {
 data2 = JSON.parse(xmlHttp.responseText);
 data = document.getElementsByTagName('body')[0].innerHTML;
 var new_string;
for (var key in data2) {
    var s=data2[key];
    if (key=="t") {t=Math.round(data2[key]);s="температура "+ t +"°C";}
    new_string = data.replace(new RegExp('{{'+key+'}}', 'g'), s);
    data = new_string;
}
 document.getElementsByTagName('body')[0].innerHTML = new_string;
 init(t);
 handleServerResponse();
}
function val(id){
 var v = document.getElementById(id).value;
 return v;
}
function send_request(submit,server){
 request = new XMLHttpRequest();
 request.open("GET", server, true);
 request.send();
 save_status(submit,request);
}
function sendMqtt(submit,texts) {
	if (confirm(texts)) {
	  server = "/refr_mqtt?device=ok";
	  send_request(submit,server);
	  return true;
	} else {
	  return false;
	}
}
function save_status(submit,request){
 old_submit = submit.value;
 request.onreadystatechange = function() {
  if (request.readyState != 4) return;
  submit.value = request.responseText;
  setTimeout(function(){
   submit.value=old_submit;
   submit_disabled(false);
  }, 1000);
 }
 submit.value = 'Подождите...';
 submit_disabled(true);
}
function submit_disabled(request){
 var inputs = document.getElementsByTagName("input");
 for (var i = 0; i < inputs.length; i++) {
  if (inputs[i].type === 'submit') {inputs[i].disabled = request;}
 }
}
function loadShort() {
    if (xmlHttp.readyState === 0 || xmlHttp.readyState == 4) {
        xmlHttp.open('GET', '/configsshort.json', true);
        xmlHttp.send(null);
        xmlHttp.onload = function (e) {
            jsonResponse = JSON.parse(xmlHttp.responseText);
            document.getElementById("rssi").innerHTML = jsonResponse["rssi"];
            document.getElementById("dateNow").innerHTML = jsonResponse["dateNow"];
            document.getElementById("time").innerHTML = jsonResponse["time"];
            var tNew = jsonResponse["t"];
            document.getElementById("t").innerHTML = "температура "+ Math.round(jsonResponse["t"]) +"°C";
            init(tNew, hNew);
        }
    }
}
function toggle(target) {
 var curVal = document.getElementById(target).className;
 document.getElementById(target).className = (curVal === 'hidden') ? 'show' : 'hidden';
}
function init(tt) {
	 Temperature = new steelseries.Linear('canvasTemperature', {
		 width: 140,
		 height: 320,
		 gaugeType: steelseries.GaugeType.TYPE2,
		 titleString: "Термометр в бассейне",
		 minValue: 15,
		 maxValue: 33,
		 unitString: "°C",
		 threshold: 29,
		 lcdVisible: true
	 });
    Temperature.setBackgroundColor(steelseries.BackgroundColor.STAINLESS);
    Temperature.setFrameDesign(steelseries.FrameDesign.BLACK_METAL);
    Temperature.setValueColor(steelseries.ColorDef.RED);
    Temperature.setLcdColor(steelseries.LcdColor.SECTIONS);
    Temperature.setLedColor(steelseries.LedColor.RED_LED);

    Temperature.setValueAnimated(tt);
 }
function run(delay) {
    //функция что-то делает
    //alert("выполняется обработка UI")
    loadShort();
    var timeout = setTimeout(function () {
        run(60000)
    }, delay);
 }
