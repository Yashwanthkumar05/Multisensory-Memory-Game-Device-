from flask import Flask, request, render_template, redirect, url_for, session
from flask_sqlalchemy import SQLAlchemy
from datetime import datetime

app = Flask(__name__)
app.secret_key = "secret123"

# Database setup (SQLite)
app.config['SQLALCHEMY_DATABASE_URI'] = 'sqlite:///game.db'
app.config['SQLALCHEMY_TRACK_MODIFICATIONS'] = False
db = SQLAlchemy(app)

# Database model
class PlayerData(db.Model):
    id = db.Column(db.Integer, primary_key=True)
    name = db.Column(db.String(100))
    level = db.Column(db.String(50))
    time_taken = db.Column(db.String(50))
    accuracy = db.Column(db.String(50))
    correct = db.Column(db.String(50))
    wrong = db.Column(db.String(50))
    score = db.Column(db.String(50))
    suggestion = db.Column(db.String(200))
    timestamp = db.Column(db.DateTime, default=datetime.utcnow)

# Create DB if not exists
with app.app_context():
    db.create_all()

# ✅ GLOBAL VARIABLE - This stores the current player name for ESP32
current_player_name = "Player1"

@app.route('/')
def index():
    if session.get("name_entered"):
        return redirect(url_for("results"))
    return render_template('index.html')

@app.route('/enter_name', methods=['POST'])
def enter_name():
    global current_player_name
    
    name = request.form.get("name")
    if name and name.strip():
        # Store in session
        session["current_name"] = name.strip()
        session["name_entered"] = True
        session["rounds_completed"] = 0
        
        # ✅ CRITICAL: Update global variable for ESP32
        current_player_name = name.strip()
        
        print("")
        print("=" * 50)
        print("✅✅✅ NAME ENTERED ON WEBSITE")
        print(f"     Name: '{name.strip()}'")
        print(f"     Global Variable: '{current_player_name}'")
        print(f"     Session Variable: '{session.get('current_name')}'")
        print("     ESP32 can now retrieve this name!")
        print("=" * 50)
        print("")
        
    return redirect(url_for("results"))

@app.route('/get_current_name')
def get_current_name():
    global current_player_name
    
    print("")
    print("=" * 50)
    print("📡📡📡 ESP32 REQUESTING NAME")
    print(f"     Returning: '{current_player_name}'")
    print("=" * 50)
    print("")
    
    # ✅ Return plain text (no JSON, no quotes)
    return current_player_name

@app.route('/submit', methods=['POST'])
def submit():
    # ✅ Get name from POST data (sent by ESP32)
    player_name = request.form.get('name', 'Unknown')
    level = request.form.get('level', '0')
    time_taken = request.form.get('time', '0')
    accuracy = request.form.get('accuracy', '0')
    correct = request.form.get('correct', '0')
    wrong = request.form.get('wrong', '0')
    score = request.form.get('score', '0')
    suggestion = request.form.get('suggestion', 'N/A')
    
    print("")
    print("=" * 50)
    print("💾💾💾 RECEIVED DATA FROM ESP32")
    print(f"     Player Name: '{player_name}'")
    print(f"     Level: {level}")
    print(f"     Time: {time_taken}s")
    print(f"     Accuracy: {accuracy}%")
    print(f"     Correct: {correct}")
    print(f"     Wrong: {wrong}")
    print(f"     Score: {score}")
    print(f"     Suggestion: {suggestion}")
    print("=" * 50)
    
    # Save to database
    data = PlayerData(
        name=player_name,
        level=level,
        time_taken=time_taken,
        accuracy=accuracy,
        correct=correct,
        wrong=wrong,
        score=score,
        suggestion=suggestion
    )
    
    try:
        db.session.add(data)
        db.session.commit()
        print("✅✅✅ DATA SAVED TO DATABASE!")
        print(f"     Saved for player: '{player_name}'")
        print("=" * 50)
        print("")
        return {"status": "ok", "message": "Data saved successfully"}, 200
    except Exception as e:
        print("❌❌❌ DATABASE ERROR!")
        print(f"     Error: {str(e)}")
        print("=" * 50)
        print("")
        return {"status": "error", "message": str(e)}, 500

@app.route('/results')
def results():
    players = PlayerData.query.order_by(PlayerData.timestamp.desc()).all()

    # Compute averages per player name
    averages = {}
    for p in players:
        name = p.name
        if name not in averages:
            averages[name] = {
                "score_sum": 0,
                "accuracy_sum": 0,
                "time_sum": 0,
                "count": 0,
                "correct_count": 0,
                "wrong_count": 0
            }

        try: score = float(p.score)
        except: score = 0
        try: accuracy = float(p.accuracy)
        except: accuracy = 0
        try: time_taken = float(p.time_taken)
        except: time_taken = 0

        averages[name]["score_sum"] += score
        averages[name]["accuracy_sum"] += accuracy
        averages[name]["time_sum"] += time_taken
        averages[name]["count"] += 1

        # Count correct/wrong based on accuracy
        if accuracy == 100:
            averages[name]["correct_count"] += 1
        else:
            averages[name]["wrong_count"] += 1

    # Calculate final averages
    for key, val in averages.items():
        val["avg_score"] = round(val["score_sum"] / val["count"], 2) if val["count"] else 0
        val["avg_accuracy"] = round(val["accuracy_sum"] / val["count"], 2) if val["count"] else 0
        val["avg_time"] = round(val["time_sum"] / val["count"], 2) if val["count"] else 0

    max_reached = session.get("rounds_completed", 0) >= 9

    return render_template('results.html', 
                         players=players, 
                         averages=averages, 
                         max_reached=max_reached, 
                         max_rounds=9,
                         current_name=session.get("current_name", ""))

@app.route('/feedback/<player_name>')
def player_feedback(player_name):
    """Show individual feedback page for a specific player"""
    
    print(f"🔍 Feedback requested for player: '{player_name}'")
    
    # Get all games for this player from database
    player_games = PlayerData.query.filter_by(name=player_name).order_by(PlayerData.timestamp.desc()).all()
    
    print(f"📊 Found {len(player_games)} games for player '{player_name}'")
    
    if not player_games:
        print(f"❌ No games found for player '{player_name}', redirecting to results")
        return redirect(url_for('results'))
    
    # Calculate this player's averages
    total_time = 0
    total_accuracy = 0
    total_score = 0
    correct_count = 0
    wrong_count = 0
    
    for game in player_games:
        try: 
            time_val = float(game.time_taken)
        except: 
            time_val = 0
            
        try: 
            accuracy_val = float(game.accuracy)
        except: 
            accuracy_val = 0
            
        try: 
            score_val = float(game.score)
        except: 
            score_val = 0
        
        total_time += time_val
        total_accuracy += accuracy_val
        total_score += score_val
        
        # Count correct/wrong based on accuracy
        if accuracy_val == 100.0:
            correct_count += 1
        else:
            wrong_count += 1
    
    game_count = len(player_games)
    
    # Create average object
    player_avg = {
        'avg_time': f"{total_time/game_count:.1f}s",
        'avg_accuracy': f"{total_accuracy/game_count:.1f}%", 
        'avg_score': round(total_score/game_count, 1),
        'correct_count': correct_count,
        'wrong_count': wrong_count
    }
    
    return render_template('feedback.html', 
                         player_name=player_name,
                         player_avg=player_avg,
                         game_count=game_count,
                         player_games=player_games)

@app.route('/next_player')
def next_player():
    global current_player_name
    
    # Clear session
    session.pop("name_entered", None)
    session.pop("current_name", None)
    session.pop("rounds_completed", None)
    
    # Reset global variable
    current_player_name = "Player1"
    
    print("")
    print("=" * 50)
    print("🔄 RESET FOR NEXT PLAYER")
    print(f"     Global Variable Reset: '{current_player_name}'")
    print("=" * 50)
    print("")
    
    return redirect(url_for("index"))

@app.route('/debug_name')
def debug_name():
    """Debug endpoint to check current name status"""
    global current_player_name
    return {
        "global_name": current_player_name,
        "session_name": session.get("current_name", "None"),
        "session_entered": session.get("name_entered", False),
        "message": "This is what ESP32 will receive when it calls /get_current_name"
    }

@app.route('/debug_db')
def debug_db():
    """Debug endpoint to see all database entries"""
    players = PlayerData.query.order_by(PlayerData.timestamp.desc()).all()
    
    data = {
        "total_entries": len(players),
        "entries": []
    }
    
    for p in players:
        data["entries"].append({
            "id": p.id,
            "name": p.name,
            "level": p.level,
            "time": p.time_taken,
            "accuracy": p.accuracy,
            "correct": p.correct,
            "wrong": p.wrong,
            "score": p.score,
            "suggestion": p.suggestion,
            "timestamp": p.timestamp.strftime("%Y-%m-%d %H:%M:%S")
        })
    
    return data

if __name__ == '__main__':
    print("")
    print("=" * 50)
    print("🚀 FLASK SERVER STARTING")
    print("=" * 50)
    print("")
    app.run(host='0.0.0.0', port=5000, debug=True)