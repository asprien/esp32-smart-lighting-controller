function p = model_parameters()
% Adjustable normalized model parameters; no lux calibration is implied.
p.sourceRms = 24;
p.frequency = 50;
p.loadOhm = 57.6;
p.sampleTime = 1e-4;
p.filterTime = 0.04;
p.lampSensorGain = 0.30;
p.autoGain = 2.0;
p.deadband = 0.005;
p.commandRate = 1.0; % normalized command per second
p.angles = 0:180;
a = deg2rad(p.angles);
p.powerFraction = max(0, 1 - a/pi + sin(2*a)/(2*pi));
p.powerFraction(end) = 0;
p.commandGrid = linspace(0,1,1001);
% Command denotes requested RMS voltage fraction, not power fraction.
p.angleForCommand = interp1(fliplr(sqrt(p.powerFraction)), ...
    fliplr(p.angles), p.commandGrid, 'linear');
p.angleForCommand(1) = 180;
p.angleForCommand(end) = 0;
end
