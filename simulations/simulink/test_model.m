function test_model()
% Behavioral regression tests for independent zones and ideal power model.
p = model_parameters();
ambient = [0.2 0.2 0.6 0.6; 0.6 0.6 0.2 0.2; 0.2 0.2 0.7 0.7];
mode = [2 2 2 2; 2 2 2 2; 1 1 1 1];
manual = [0.4; 0.4; 0.55];
target = [0.75; 0.75; 0.75];
r = run_simulation(ambient,mode,manual,target,true);
assert(all(r.command(1,:)==0) && all(r.power(1,:)==0) && ...
       all(r.angle(1,:)==180),'Channels are not OFF at startup.');
before = find(r.time>=1.8,1); after = find(r.time>=3.8,1);
assert(r.command(after,1) < r.command(before,1)-0.05, 'Zone 1 did not dim.');
assert(r.command(after,2) > r.command(before,2)+0.05, 'Zone 2 did not brighten.');
assert(abs(r.command(after,3)-r.command(before,3))<0.002, 'Manual zone changed with LDR.');
assert(abs(r.command(after,1)-r.command(before,1))>0.05 && ...
       abs(r.command(after,2)-r.command(before,2))>0.05,'Independent control failed.');
onlyOne = [0.2 0.2 0.6 0.6; 0.4 0.4 0.4 0.4; 0.2 0.2 0.2 0.2];
isolated = run_simulation(onlyOne,mode,manual,target,false);
assert(isolated.command(after,1)<isolated.command(before,1)-0.05, ...
    'Illuminated zone 1 did not dim.');
assert(all(abs(isolated.command(after,2:3)-isolated.command(before,2:3))<0.002), ...
    'Zone 1 illumination affected another channel.');
assert(all(r.angle(:)>=-1e-6 & r.angle(:)<=180+1e-6),'Phase angle out of bounds.');
assert(all(r.power(:)>=-1e-6 & r.power(:)<=10+1e-6),'Power out of bounds.');
off = run_simulation([0.2;0.2;0.2],[0;0;0],[0.8;0.8;0.8],target,false);
assert(max(abs(off.command(:)))<1e-8 && max(abs(off.power(:)))<1e-8,'OFF is not zero.');
switchOff = run_simulation([0.2;0.2;0.2], ...
    [1 1 0 0; 1 1 1 1; 1 1 1 1],[0.8;0.4;0.6],target,false);
afterOff = switchOff.time>=2.001;
assert(all(switchOff.command(afterOff,1)==0) && all(switchOff.power(afterOff,1)==0), ...
    'OFF transition did not immediately cut the channel.');
steady = run_simulation([0.3;0.4;0.5],[2;2;2],[0;0;0],target,false);
last = steady.time>=3;
assert(all(max(steady.command(last,:),[],1)-min(steady.command(last,:),[],1)<0.02), ...
    'Controller oscillates at constant ambient light.');
% Compare the actual ideal switched waveform with the analytic RMS formula.
window = r.time>=3.8 & r.time<4;
for k=1:3
    angle = median(r.angle(window,k));
    expected = p.sourceRms*sqrt(max(0,1-angle/180+sin(deg2rad(2*angle))/(2*pi)));
    measured = sqrt(mean(r.voltage(window,k).^2));
    assert(abs(expected-measured)<0.6,'Switched waveform RMS does not match theory.');
end
fprintf('Simulink tests passed: zone isolation, manual, OFF, stability, angle, power, RMS.\n');
end
