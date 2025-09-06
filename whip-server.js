const express = require('express');
const { v4: uuidv4 } = require('uuid');
const fs = require('fs');
const path = require('path');

const app = express();
const port = 8080;

// Store active sessions
const sessions = new Map();

// Middleware to parse text bodies (SDP)
app.use('/whip', express.text({ type: 'application/sdp' }));
app.use(express.json());

// Create logs directory if it doesn't exist
const logsDir = path.join(__dirname, 'logs');
if (!fs.existsSync(logsDir)) {
  fs.mkdirSync(logsDir);
}

// Function to parse and analyze SDP
function analyzeSDP(sdp, type = 'offer') {
  const lines = sdp.split('\n');
  const analysis = {
    version: null,
    sessionName: null,
    mediaLines: [],
    codecs: [],
    iceCredentials: {},
    fingerprint: null,
    setup: null,
    bundleGroups: []
  };

  let currentMedia = null;

  lines.forEach(line => {
    const trimmed = line.trim();
    if (!trimmed) return;

    // Version
    if (trimmed.startsWith('v=')) {
      analysis.version = trimmed.substring(2);
    }
    
    // Session name
    if (trimmed.startsWith('s=')) {
      analysis.sessionName = trimmed.substring(2);
    }
    
    // Media line
    if (trimmed.startsWith('m=')) {
      const parts = trimmed.split(' ');
      currentMedia = {
        type: parts[0].substring(2), // audio/video
        port: parts[1],
        protocol: parts[2],
        payloadTypes: parts.slice(3),
        codecs: [],
        direction: null
      };
      analysis.mediaLines.push(currentMedia);
    }
    
    // RTP map (codec information)
    if (trimmed.startsWith('a=rtpmap:')) {
      const codecInfo = trimmed.substring(9);
      const [payloadType, codecDetails] = codecInfo.split(' ');
      const [codec, ...params] = codecDetails.split('/');
      
      const codecObj = {
        payloadType: parseInt(payloadType),
        codec,
        sampleRate: params[0] ? parseInt(params[0]) : null,
        channels: params[1] ? parseInt(params[1]) : null
      };
      
      analysis.codecs.push(codecObj);
      if (currentMedia) {
        currentMedia.codecs.push(codecObj);
      }
    }
    
    // ICE credentials
    if (trimmed.startsWith('a=ice-ufrag:')) {
      analysis.iceCredentials.ufrag = trimmed.substring(12);
    }
    if (trimmed.startsWith('a=ice-pwd:')) {
      analysis.iceCredentials.pwd = trimmed.substring(10);
    }
    
    // DTLS fingerprint
    if (trimmed.startsWith('a=fingerprint:')) {
      analysis.fingerprint = trimmed.substring(14);
    }
    
    // Setup attribute
    if (trimmed.startsWith('a=setup:')) {
      analysis.setup = trimmed.substring(8);
    }
    
    // Media direction
    if (currentMedia && (trimmed === 'a=sendonly' || trimmed === 'a=recvonly' || trimmed === 'a=sendrecv' || trimmed === 'a=inactive')) {
      currentMedia.direction = trimmed.substring(2);
    }
    
    // Bundle groups
    if (trimmed.startsWith('a=group:BUNDLE')) {
      analysis.bundleGroups.push(trimmed.substring(15).trim().split(' '));
    }
  });

  return analysis;
}

// Function to dump SDP to file and console
function dumpSDP(sdp, type = 'offer', sessionId = null) {
  const timestamp = new Date().toISOString();
  const filename = `${type}_${sessionId || 'unknown'}_${Date.now()}.sdp`;
  const filepath = path.join(logsDir, filename);
  
  // Write raw SDP to file
  fs.writeFileSync(filepath, sdp);
  
  // Analyze SDP
  const analysis = analyzeSDP(sdp, type);
  
  // Console logging with colors
  console.log('\n' + '='.repeat(80));
  console.log(`📡 SDP ${type.toUpperCase()} RECEIVED`);
  console.log('='.repeat(80));
  console.log(`🕐 Timestamp: ${timestamp}`);
  console.log(`📁 File: ${filename}`);
  if (sessionId) console.log(`🆔 Session: ${sessionId}`);
  console.log('─'.repeat(80));
  
  // Analysis summary
  console.log('📊 SDP ANALYSIS:');
  console.log(`   Version: ${analysis.version}`);
  console.log(`   Session: ${analysis.sessionName}`);
  console.log(`   Media Lines: ${analysis.mediaLines.length}`);
  
  analysis.mediaLines.forEach((media, index) => {
    console.log(`   Media ${index + 1}: ${media.type} (${media.direction || 'no direction'})`);
    console.log(`     Port: ${media.port}, Protocol: ${media.protocol}`);
    console.log(`     Codecs: ${media.codecs.map(c => c.codec).join(', ')}`);
  });
  
  if (analysis.iceCredentials.ufrag) {
    console.log(`   ICE ufrag: ${analysis.iceCredentials.ufrag}`);
  }
  if (analysis.fingerprint) {
    console.log(`   DTLS Fingerprint: ${analysis.fingerprint.substring(0, 47)}...`);
  }
  if (analysis.setup) {
    console.log(`   DTLS Setup: ${analysis.setup}`);
  }
  
  console.log('─'.repeat(80));
  
  // Raw SDP dump with line numbers
  console.log('📄 RAW SDP:');
  const lines = sdp.split('\n');
  lines.forEach((line, index) => {
    if (line.trim()) {
      console.log(`${String(index + 1).padStart(3, ' ')}: ${line}`);
    }
  });
  
  console.log('='.repeat(80));
  
  return { filepath, analysis };
}

// Generate a simple SDP answer
function generateSDPAnswer(offer, sessionId) {
  // This is a very basic SDP answer - in production you'd use a proper WebRTC library
  const offerLines = offer.split('\n');
  const answerLines = [];
  
  // Basic SDP structure for answer
  answerLines.push('v=0');
  answerLines.push(`o=whip-server ${Date.now()} 2 IN IP4 127.0.0.1`);
  answerLines.push('s=WHIP Server Answer');
  answerLines.push('t=0 0');
  
  // Copy bundle groups
  offerLines.forEach(line => {
    if (line.startsWith('a=group:BUNDLE')) {
      answerLines.push(line);
    }
  });
  
  let inMediaSection = false;
  let mediaType = '';
  
  offerLines.forEach(line => {
    const trimmed = line.trim();
    
    // Media line
    if (trimmed.startsWith('m=')) {
      inMediaSection = true;
      mediaType = trimmed.split(' ')[0].substring(2);
      // Change port to 9 for bundle
      const parts = trimmed.split(' ');
      parts[1] = '9';
      answerLines.push(parts.join(' '));
      return;
    }
    
    // Connection line
    if (trimmed.startsWith('c=')) {
      answerLines.push('c=IN IP4 0.0.0.0');
      return;
    }
    
    // RTCP line
    if (trimmed.startsWith('a=rtcp:')) {
      answerLines.push('a=rtcp:9 IN IP4 0.0.0.0');
      return;
    }
    
    // Copy ICE credentials
    if (trimmed.startsWith('a=ice-ufrag:') || 
        trimmed.startsWith('a=ice-pwd:') ||
        trimmed.startsWith('a=ice-options:')) {
      answerLines.push(trimmed);
      return;
    }
    
    // Copy fingerprint and setup
    if (trimmed.startsWith('a=fingerprint:')) {
      answerLines.push(trimmed);
      return;
    }
    
    // Setup - respond with active if offer is actpass
    if (trimmed.startsWith('a=setup:')) {
      if (trimmed === 'a=setup:actpass') {
        answerLines.push('a=setup:active');
      } else {
        answerLines.push(trimmed);
      }
      return;
    }
    
    // Change direction from sendonly to recvonly
    if (trimmed === 'a=sendonly') {
      answerLines.push('a=recvonly');
      return;
    }
    
    // Copy other important attributes
    if (trimmed.startsWith('a=mid:') ||
        trimmed.startsWith('a=rtcp-mux') ||
        trimmed.startsWith('a=rtpmap:') ||
        trimmed.startsWith('a=rtcp-fb:') ||
        trimmed.startsWith('a=fmtp:') ||
        trimmed.startsWith('a=extmap:')) {
      answerLines.push(trimmed);
      return;
    }
  });
  
  return answerLines.join('\n') + '\n';
}

// WHIP endpoint
app.post('/whip', (req, res) => {
  try {
    const offer = req.body;
    const contentType = req.headers['content-type'];
    
    console.log(`\n🔄 Incoming WHIP request from ${req.ip}`);
    console.log(`📋 Content-Type: ${contentType}`);
    console.log(`📏 Content-Length: ${offer.length} bytes`);
    
    if (contentType !== 'application/sdp') {
      console.log('❌ Invalid content type');
      return res.status(400).send('Content-Type must be application/sdp');
    }
    
    if (!offer || offer.trim() === '') {
      console.log('❌ Empty SDP offer');
      return res.status(400).send('Empty SDP offer');
    }
    
    // Generate session ID
    const sessionId = uuidv4();
    
    // Dump the incoming SDP offer
    const { filepath, analysis } = dumpSDP(offer, 'offer', sessionId);
    
    // Generate SDP answer
    const answer = generateSDPAnswer(offer, sessionId);
    
    // Dump the outgoing SDP answer
    dumpSDP(answer, 'answer', sessionId);
    
    // Store session
    sessions.set(sessionId, {
      id: sessionId,
      offer,
      answer,
      createdAt: new Date(),
      filepath
    });
    
    // Send response
    res.set({
      'Content-Type': 'application/sdp',
      'Location': `/whip/sessions/${sessionId}`,
      'Access-Control-Allow-Origin': '*',
      'Access-Control-Expose-Headers': 'Location'
    });
    
    console.log(`✅ Session created: ${sessionId}`);
    console.log(`📤 Sending SDP answer (${answer.length} bytes)`);
    
    res.status(201).send(answer);
    
  } catch (error) {
    console.error('❌ Error processing WHIP request:', error);
    res.status(500).send('Internal server error');
  }
});

// Handle ICE candidates (PATCH)
app.patch('/whip/sessions/:sessionId', (req, res) => {
  const { sessionId } = req.params;
  const candidate = req.body;
  
  console.log(`\n🧊 ICE candidate for session ${sessionId}:`);
  console.log(JSON.stringify(candidate, null, 2));
  
  if (!sessions.has(sessionId)) {
    console.log('❌ Session not found');
    return res.status(404).send('Session not found');
  }
  
  // In a real implementation, you would add the ICE candidate to the peer connection
  console.log('✅ ICE candidate accepted');
  res.status(204).send();
});

// Delete session (DELETE)
app.delete('/whip/sessions/:sessionId', (req, res) => {
  const { sessionId } = req.params;
  
  console.log(`\n🗑️  Delete request for session ${sessionId}`);
  
  if (!sessions.has(sessionId)) {
    console.log('❌ Session not found');
    return res.status(404).send('Session not found');
  }
  
  sessions.delete(sessionId);
  console.log('✅ Session deleted');
  res.status(204).send();
});

// Get session info (for debugging)
app.get('/whip/sessions/:sessionId', (req, res) => {
  const { sessionId } = req.params;
  
  if (!sessions.has(sessionId)) {
    return res.status(404).json({ error: 'Session not found' });
  }
  
  const session = sessions.get(sessionId);
  res.json({
    id: session.id,
    createdAt: session.createdAt,
    hasOffer: !!session.offer,
    hasAnswer: !!session.answer,
    filepath: session.filepath
  });
});

// List all sessions (for debugging)
app.get('/whip/sessions', (req, res) => {
  const sessionList = Array.from(sessions.values()).map(session => ({
    id: session.id,
    createdAt: session.createdAt,
    filepath: session.filepath
  }));
  
  res.json({
    count: sessionList.length,
    sessions: sessionList
  });
});

// Health check
app.get('/health', (req, res) => {
  res.json({ 
    status: 'ok', 
    timestamp: new Date().toISOString(),
    activeSessions: sessions.size,
    logsDirectory: logsDir
  });
});

// CORS preflight
app.options('/whip', (req, res) => {
  res.set({
    'Access-Control-Allow-Origin': '*',
    'Access-Control-Allow-Methods': 'POST, PATCH, DELETE',
    'Access-Control-Allow-Headers': 'Content-Type',
  });
  res.status(204).send();
});

// Start server
app.listen(port, () => {
  console.log('🚀 WHIP Server Started');
  console.log('='.repeat(50));
  console.log(`📡 WHIP Endpoint: http://localhost:${port}/whip`);
  console.log(`🏥 Health Check: http://localhost:${port}/health`);
  console.log(`📊 Sessions API: http://localhost:${port}/whip/sessions`);
  console.log(`📁 Logs Directory: ${logsDir}`);
  console.log('='.repeat(50));
  console.log('Waiting for WHIP requests...\n');
});

// Graceful shutdown
process.on('SIGINT', () => {
  console.log('\n🛑 Shutting down WHIP server...');
  console.log(`📊 Final session count: ${sessions.size}`);
  process.exit(0);
});
